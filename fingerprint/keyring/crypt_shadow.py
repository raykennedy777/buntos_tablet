"""A shadow hash for a test password. Python 3.13 has no crypt module any more."""
import ctypes

_lib = ctypes.CDLL("libcrypt.so.1")
_lib.crypt.restype = ctypes.c_char_p


def hash(password):     # noqa: A001
    return _lib.crypt(password.encode(), b"$6$fpkeytest").decode()
