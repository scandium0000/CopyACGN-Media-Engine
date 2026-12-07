# Independent MP4 test vector

## `independent_av.mp4.base64`

This encodes an actual MP4 file produced by an independent encoder/muxer, not a byte stream assembled by `mp4_test_builder.hpp` or by CME. The decoded MP4 is checked into the repository as Base64 text so the same fixture can be applied through text-only source update channels without binary corruption. Normal CME builds and tests do not need FFmpeg or any codec installed.

- Decoded MP4 size: 3,954 bytes
- Decoded MP4 SHA-256: `632a47c55aa03ca33b7b4ca94caa22e0b179f137acf1f53b9c859ba29d643890`
- Base64 text SHA-256: `dcdb11251c8e9c7b16ccf6c9537d2f4e4790f45192a19b57b79156093f20236b`
- Generator: FFmpeg 5.1.9 (`mpeg4` video encoder, native AAC encoder, MP4 muxer)
- Track 0: Track ID 1, `vide`, `mp4v`, 16x16, media timescale 1,000, four Samples
- Track 1: Track ID 2, `soun`, `mp4a`, media timescale 8,000, five Samples

Generation command:

```bash
ffmpeg -hide_banner -loglevel error -y \
  -f lavfi -i 'testsrc2=size=16x16:rate=4:duration=1' \
  -f lavfi -i 'sine=frequency=1000:sample_rate=8000:duration=0.5' \
  -map 0:v:0 -map 1:a:0 \
  -c:v mpeg4 -q:v 5 -g 4 -bf 0 \
  -c:a aac -b:a 32k -video_track_timescale 1000 \
  -movflags +faststart -fflags +bitexact -flags:v +bitexact -flags:a +bitexact \
  -map_metadata -1 independent_av.mp4
base64 -w 76 independent_av.mp4 > independent_av.mp4.base64
```

To recover the original binary for independent inspection:

```bash
base64 -d independent_av.mp4.base64 > independent_av.mp4
sha256sum independent_av.mp4
```

The fixed expectations were captured independently with FFprobe 5.1.9. `-ignore_editlist 1` is intentional: CME currently exposes the raw media timeline and does not apply Edit Lists.

```bash
ffprobe -v error -ignore_editlist 1 \
  -show_entries stream=index,id,codec_name,codec_type,time_base,duration_ts,nb_frames,width,height,sample_rate:packet=stream_index,pts,dts,duration,size,pos \
  -of json independent_av.mp4
```

| Track | Format | Sample | Absolute offset | Size | Raw DTS=PTS | Duration |
|---:|---|---:|---:|---:|---:|---:|
| 0 | `mp4v` | 0 | 1998 | 210 | 0 | 250 |
| 0 | `mp4v` | 1 | 2907 | 7 | 250 | 250 |
| 0 | `mp4v` | 2 | 3839 | 108 | 500 | 250 |
| 0 | `mp4v` | 3 | 3947 | 7 | 750 | 250 |
| 1 | `mp4a` | 0 | 1488 | 510 | 0 | 1024 |
| 1 | `mp4a` | 1 | 2208 | 200 | 1024 | 1024 |
| 1 | `mp4a` | 2 | 2408 | 499 | 2048 | 1024 |
| 1 | `mp4a` | 3 | 2914 | 400 | 3072 | 1024 |
| 1 | `mp4a` | 4 | 3314 | 525 | 4096 | 928 |

`cme.mp4_real_media` discovers the actual top-level `moov`, opens both Metadata and Demux APIs, checks the Track metadata and every fixed Sample expectation above, reads all nine compressed Packets, and compares their bytes with the checked-in file. It does not decode audio or video.

This one independently generated vector is a regression check, not broad MP4 conformance certification. Additional independently sourced files, fragmented media, Edit List behavior, and differential testing remain separate hardening work.
