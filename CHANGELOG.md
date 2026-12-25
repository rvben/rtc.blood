# Changelog

All notable changes to this project will be documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/).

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
