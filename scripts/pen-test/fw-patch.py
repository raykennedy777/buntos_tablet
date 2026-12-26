# fw-patch.py <novatek_ts_fw_boe.bin, version 0x09> <folder>: makes test images of the touch firmware for fw-values.sh. Each has one changed instruction: the one that
# loads the pressure for the report (0x19bcc: lhi r0,[r0+0x58]) loads another value. The chip that decodes the pen sends it in the pressure field.
# The images are changed vendor files: not for git, only for the RAM of the controller.
import hashlib, os, struct, sys

SHA, ILM, AT, OLD = '42c29a9c8273', 0x200, 0x19bcc, bytes.fromhex('0200002c')
GP = 0x116460
def lhi_gp(a): return struct.pack('>I', 0x1e << 25 | (a - GP) >> 1 & 0x3ffff)  # lhi.gp r0,[a]: 16 bits, a within 256 KB of GP
IMAGES = {
    'const': bytes.fromhex('44000123'),  # movi r0,0x123: proves that the value goes this way
    'count': lhi_gp(0x1163ce),           # words rejected one after the other; an accepted word sets it to 0
    'good': bytes.fromhex('0200004f'),   # lhi r0,[r0+0x9e]: filtered pressure, only from accepted words
    'w1-hi': lhi_gp(0x120202), 'w1-lo': lhi_gp(0x120200),  # word 1: bits 23 to 16, bits 15 to 0
    'w2-hi': lhi_gp(0x120206), 'w2-lo': lhi_gp(0x120204)}

TABLE = []
for i in range(256):
    c = i << 24
    for _ in range(8): c = (c << 1 ^ 0x04c11db7 if c >> 31 else c << 1) & 0xffffffff
    TABLE.append(c)

def crc(data):  # CRC-32, no reflection, no final XOR, over 32-bit words, highest byte first
    c = 0xffffffff
    for i in range(0, len(data), 4):
        for x in data[i:i + 4][::-1]: c = c << 8 & 0xffffffff ^ TABLE[c >> 24 ^ x]
    return c

def sums(b):  # [(place of the checksum, first byte, length)]: the program in both headers, then each header without its own checksum
    n = struct.unpack_from('<I', b, 8)[0] + 1
    return [(0x18, ILM, n), (0x118, ILM, n), (0xfc, 0, 0xfc), (0x1fc, 0x100, 0xfc)]

def check(b):
    for at, start, n in sums(b): assert struct.unpack_from('<I', b, at)[0] == crc(b[start:start + n]), 'checksum at %#x' % at

if __name__ == '__main__':
    b = open(sys.argv[1], 'rb').read(); out = sys.argv[2]
    assert hashlib.sha256(b).hexdigest().startswith(SHA), 'another firmware'
    check(b); assert b[ILM + AT:ILM + AT + 4] == OLD and b[ILM + 0x1354e:ILM + 0x13552] == bytes.fromhex('3c13ffb7')
    assert lhi_gp(0x1163ce) == bytes.fromhex('3c03ffb7')
    os.makedirs(out, exist_ok=True)
    for name, code in IMAGES.items():
        x = bytearray(b); x[ILM + AT:ILM + AT + 4] = code
        for at, start, n in sums(x): struct.pack_into('<I', x, at, crc(x[start:start + n]))
        check(x); diff = [i for i in range(len(b)) if x[i] != b[i]]
        assert all(i in range(ILM + AT, ILM + AT + 4) or any(i in range(at, at + 4) for at, _, _ in sums(x)) for i in diff)
        open('%s/%s.bin' % (out, name), 'wb').write(x); print('%-6s %s  %d bytes changed' % (name, code.hex(' '), len(diff)))
