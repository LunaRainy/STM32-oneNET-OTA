# SHA-256 provenance / 来源

Brad Conte, [B-Con/crypto-algorithms, cfbde48](https://github.com/B-Con/crypto-algorithms/tree/cfbde48414baacf51fc7c74f275190881f037d32), sha256.c and sha256.h.
The author releases this educational implementation into the public domain without warranty.
Local changes use string.h for portability and an unsigned WORD cast before the 24-bit shift.
The fixed 32-byte-key HMAC wrapper in ../ota.c follows [RFC 2104](https://www.rfc-editor.org/rfc/rfc2104.html).
Tests compare the device verifier with packages built using Python hmac. This is a teaching prototype, without a side-channel assessment or hardware key isolation.

代码来自 Brad Conte 的公有领域教学实现。为兼容工具链改用 string.h，并在左移 24 位前显式转换为无符号 WORD。
工程用 Python 标准库生成认证包，交由 C 端验证。未进行侧信道评估，设备密钥没有硬件隔离。
