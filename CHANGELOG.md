# Changelog

All notable changes to this project will be documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/).

## [0.1.2](https://github.com/rvben/rtc.blood/compare/v0.1.1...v0.1.2) - 2026-12-30

### Added

- **peer**: count the messages of a channel that have arrived ([a4f79d5](https://github.com/rvben/rtc.blood/commit/a4f79d5d19c2826a748c655716812394cc5ca6c1))
- **peer**: leave a connection without telling the other side ([a6124ac](https://github.com/rvben/rtc.blood/commit/a6124ac71cac7f69f512ab568697ca3b128a1b10))
- **peer**: hold everything while the other side does not answer ([7a8cf36](https://github.com/rvben/rtc.blood/commit/7a8cf36c9e1c6dcf4e5f6181fa2a2f2f72584bb3))

### Fixed

- **rtp**: keep room for recovery while video is queued ([0d43fca](https://github.com/rvben/rtc.blood/commit/0d43fca9c03043bf70e832d9086b9a9f353c63e2))
- **rtp**: find the rate again within seconds after a slow time ([5b96db6](https://github.com/rvben/rtc.blood/commit/5b96db61d5ca2e1621c12b58240a57c7adc4a33f))
- **rtp**: do not measure the rate over the time without a network ([61d4bd8](https://github.com/rvben/rtc.blood/commit/61d4bd80502cc48fc3bebfa1cc10b24e4198fa10))
- **ice**: keep the choice of the other side when an old check fails ([0e3eed7](https://github.com/rvben/rtc.blood/commit/0e3eed777aa1ec03454a94e965cfe07440251f2d))
- **ice**: connect over a round trip of more than half a second ([bab2fc9](https://github.com/rvben/rtc.blood/commit/bab2fc95e60fb18dabec4a254aa7e1f3b2730318))
- **rtp**: go on with the video after the network was away ([f65c994](https://github.com/rvben/rtc.blood/commit/f65c9945d3f00aaa39fa700de961c0c7e91c03bb))
- **ice**: follow the other side to a new address ([8b26d74](https://github.com/rvben/rtc.blood/commit/8b26d74c7ac284c0754d4abe2959918dca9c8f72))
- **rtp**: find the rate again within two seconds after an outage ([42f01cd](https://github.com/rvben/rtc.blood/commit/42f01cdcda05bbdbf835dce47946fbdf6745713b))

## [0.1.1](https://github.com/rvben/rtc.blood/compare/v0.1.0...v0.1.1) - 2026-12-25

### Fixed

- **rtp**: do not stop a stream that sends nothing for want of reports ([6c00dda](https://github.com/rvben/rtc.blood/commit/6c00ddab6d7d386055703363b453b447adcd44f2))
- **rtp**: keep the limit of one stream when another reports ([f8d2faa](https://github.com/rvben/rtc.blood/commit/f8d2faaa0f6c30c3f0832ae82b8a5e5a8626e9f3))
- **rtp**: do not hold a session back after its first second ([0a668ef](https://github.com/rvben/rtc.blood/commit/0a668ef519ef460d27605201fe83cf57ae88121d))
- **rtp**: do not count packets as lost when their feedback got lost ([71ac6f1](https://github.com/rvben/rtc.blood/commit/71ac6f156adea5f4f9735b620745295c8ad20092))
- **rtp**: keep a keyframe that is made while the queue drains ([dc33db9](https://github.com/rvben/rtc.blood/commit/dc33db9c0e5e627de86efff44c765ae33b77e800))
- **rtp**: do not take a radio that is away for congestion ([298a10a](https://github.com/rvben/rtc.blood/commit/298a10ae3ea7f467cc648d2bd392e4dbe9a424b1))

## [0.1.0] - 2026-12-25

### Added

- add a WebRTC transport without I/O ([607340a](https://github.com/rvben/rtc.blood/commit/607340a7d72077628a9b5683662fd10527db15c1))
