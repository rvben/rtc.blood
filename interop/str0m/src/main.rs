//! Usage: `rtc-peer <control port>`
//!
//! Waits on the control port of the loopback interface for one datagram that describes the other
//! side, answers with its own description, and connects. It then sends every video frame back, and
//! every data channel message: a long one in parts and an empty one as the word `empty`. It prints
//! one line per event and ends with an error when nothing connects or the connection stays silent
//! for too long.
//!
//! A description is lines of `key value`: `controlling`, `ufrag`, `pwd`, `fingerprint`, `dtls`
//! (`client` or `server`), `video` (the SSRC of the media and of its retransmissions) and any number
//! of `candidate`. The video is H.264 with payload type 96, and 97 for retransmissions.

use std::error::Error;
use std::io::ErrorKind;
use std::net::{SocketAddr, UdpSocket};
use std::time::{Duration, Instant};

use str0m::ice::IceCreds;
use str0m::media::{KeyframeRequestKind, MediaData, MediaKind, Mid, Pt};
use str0m::net::{Protocol, Receive};
use str0m::rtp::Extension;
use str0m::{Candidate, Event, Input, Output, Rtc, RtcConfig};

type Result<T> = std::result::Result<T, Box<dyn Error>>;

/// Ends a run whose other side has gone away without a word.
const LIMIT: Duration = Duration::from_secs(60);

/// The longest message that str0m sends to a peer without a session description.
const MAX_MESSAGE: usize = 60_000;

fn main() -> Result<()> {
    let port: u16 = std::env::args()
        .nth(1)
        .ok_or("usage: rtc-peer <control port>")?
        .parse()?;
    let control = UdpSocket::bind(("127.0.0.1", port))?;
    control.set_read_timeout(Some(LIMIT))?;
    println!("ready");
    let media = UdpSocket::bind("127.0.0.1:0")?;
    let address = media.local_addr()?;

    let mut buffer = vec![0; 65_536];
    let (length, caller) = control.recv_from(&mut buffer)?;
    let description = String::from_utf8(buffer[..length].to_vec())?;

    let mut config = RtcConfig::new()
        .clear_codecs()
        .set_extension(1, Extension::RtpMid)
        .set_extension(2, Extension::TransportSequenceNumber)
        .set_extension(3, Extension::PlayoutDelay);
    config
        .codec_config()
        .add_h264(Pt::from(96), Some(Pt::from(97)), true, 0x64_0034);
    let mut rtc = config.build(Instant::now());
    let candidate = Candidate::host(address, "udp")?;
    rtc.add_local_candidate(candidate.clone());
    let answer = connect(&mut rtc, &description, &candidate)?;
    control.send_to(answer.as_bytes(), caller)?;
    run(rtc, &media, address, &mut buffer)
}

/// Applies the other side's description and returns our own.
fn connect(rtc: &mut Rtc, description: &str, candidate: &Candidate) -> Result<String> {
    let value = |key: &str| {
        description
            .lines()
            .find_map(|line| line.strip_prefix(key)?.strip_prefix(' '))
            .ok_or_else(|| format!("the description has no {key}"))
    };
    let controlling = value("controlling")? != "1";
    let client = value("dtls")? != "client";
    for line in description.lines() {
        if let Some(text) = line.strip_prefix("candidate ") {
            rtc.add_remote_candidate(Candidate::from_sdp_string(text)?);
        }
    }
    let (theirs, their_rtx) = value("video")?
        .split_once(' ')
        .ok_or("two numbers belong after video")?;
    let mut api = rtc.direct_api();
    let mid = Mid::from("video");
    let (ssrc, rtx) = (api.new_ssrc(), api.new_ssrc());
    api.declare_media(mid, MediaKind::Video);
    api.expect_stream_rx(
        theirs.parse::<u32>()?.into(),
        Some(their_rtx.parse::<u32>()?.into()),
        mid,
        None,
    );
    api.declare_stream_tx(ssrc, Some(rtx), mid, None);
    api.set_ice_controlling(controlling);
    api.set_remote_ice_credentials(IceCreds {
        ufrag: value("ufrag")?.to_owned(),
        pass: value("pwd")?.to_owned(),
    });
    api.set_remote_fingerprint(value("fingerprint")?.parse()?);
    let ours = api.local_ice_credentials();
    let answer = format!(
        "controlling {}\nufrag {}\npwd {}\nfingerprint {}\ndtls {}\nvideo {ssrc} {rtx}\ncandidate {}\n",
        u8::from(controlling),
        ours.ufrag,
        ours.pass,
        api.local_dtls_fingerprint(),
        if client { "client" } else { "server" },
        candidate.to_sdp_string(),
    );
    api.start_dtls(client)?;
    api.start_sctp(client);
    Ok(answer)
}

fn run(mut rtc: Rtc, media: &UdpSocket, address: SocketAddr, buffer: &mut [u8]) -> Result<()> {
    let start = Instant::now();
    loop {
        let wake = loop {
            match rtc.poll_output()? {
                Output::Timeout(at) => break at,
                Output::Transmit(packet) => {
                    media.send_to(&packet.contents, packet.destination)?;
                }
                Output::Event(event) => {
                    if handle(&mut rtc, event)? {
                        return Ok(());
                    }
                }
            }
        };
        if start.elapsed() > LIMIT {
            return Err("the test took too long".into());
        }
        // A zero timeout means none at all to the socket.
        let wait = wake
            .saturating_duration_since(Instant::now())
            .clamp(Duration::from_millis(1), Duration::from_secs(1));
        media.set_read_timeout(Some(wait))?;
        match media.recv_from(buffer) {
            Ok((length, source)) => {
                if let Ok(receive) = Receive::new(Protocol::Udp, source, address, &buffer[..length])
                {
                    let input = Input::Receive(Instant::now(), receive);
                    if rtc.accepts(&input) {
                        rtc.handle_input(input)?;
                    } else {
                        println!("refused {length} bytes after {:?}", start.elapsed());
                    }
                }
            }
            Err(error) if matches!(error.kind(), ErrorKind::WouldBlock | ErrorKind::TimedOut) => {}
            Err(error) => return Err(error.into()),
        }
        rtc.handle_input(Input::Timeout(Instant::now()))?;
    }
}

/// Prints an event and answers data. Returns whether the other side is done.
fn handle(rtc: &mut Rtc, event: Event) -> Result<bool> {
    match event {
        Event::IceConnectionStateChange(state) => println!("ice {state:?}"),
        Event::Connected => println!("connected"),
        Event::ChannelOpen(_, label) => println!("open {label}"),
        Event::ChannelData(message) => {
            println!("data {} bytes", message.data.len());
            if let Some(mut channel) = rtc.channel(message.id) {
                // str0m does not send empty messages, so a word stands for one.
                let data: &[u8] = if message.data.is_empty() {
                    b"empty"
                } else {
                    &message.data
                };
                for part in data.chunks(MAX_MESSAGE) {
                    if !channel.write(message.binary, part)? {
                        return Err("no room to send the message back".into());
                    }
                }
            }
        }
        Event::MediaData(frame) => echo(rtc, frame)?,
        Event::KeyframeRequest(request) => {
            // The frames are not ours, so whoever sent them has to make the keyframe.
            if let Some(mut writer) = rtc.writer(request.mid) {
                writer.request_keyframe(None, KeyframeRequestKind::Pli)?;
            }
        }
        Event::ChannelClose(_) => println!("close"),
        Event::Closed => {
            println!("closed");
            return Ok(true);
        }
        _ => {}
    }
    Ok(false)
}

fn echo(rtc: &mut Rtc, frame: MediaData) -> Result<()> {
    if !frame.contiguous {
        println!("a gap before the frame at {:?}", frame.time);
    }
    let writer = rtc.writer(frame.mid).ok_or("no writer for the video")?;
    writer.write(frame.pt, Instant::now(), frame.time, frame.data)?;
    Ok(())
}
