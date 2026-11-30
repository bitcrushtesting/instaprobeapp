# Shared firmware sources

Copies from the firmware repository's `common/` directory, used by both the
controller firmware and this application:

| Directory | Contents |
|-----------|----------|
| `ip_frame/` | Byte-stream framing of the host serial link (`'I' 'P'`, length, CRC-16) |
| `can_proto/` | CAN protocol definitions (`instaprobe_can.h`), used by the firmware updater |

Don't edit them here. Change them in the firmware repository, then copy them
over:

```sh
cp -R <firmware>/common/ip_frame <firmware>/common/can_proto external/common/
```
