"""A mouse for a compositor without one (zwlr_virtual_pointer_v1), without a library. It must stay: a seat without a mouse has no pointer."""
import os, socket, struct, time


class Pointer:
    def __init__(self, width, height):
        self.size = width, height
        self.s = socket.socket(socket.AF_UNIX)
        self.s.connect(f"{os.environ['XDG_RUNTIME_DIR']}/{os.environ['WAYLAND_DISPLAY']}")
        self.send(1, 1, struct.pack("=I", 2))  # wl_display.get_registry
        self.send(1, 0, struct.pack("=I", 3))  # wl_display.sync: its answer comes after all globals
        name, data = None, b""
        while True:
            data += self.s.recv(65536)
            while len(data) >= 8 and len(data) >= (size := struct.unpack_from("=I", data, 4)[0] >> 16):
                obj, op = struct.unpack_from("=I", data)[0], struct.unpack_from("=I", data, 4)[0] & 0xffff
                if obj == 2 and op == 0 and b"zwlr_virtual_pointer_manager_v1" in data[8:size]:
                    name = struct.unpack_from("=I", data, 8)[0]
                done, data = obj == 3, data[size:]
                if done:
                    interface = b"zwlr_virtual_pointer_manager_v1\0"
                    self.send(2, 0, struct.pack("=II", name, len(interface)) + interface + struct.pack("=II", 1, 4))  # wl_registry.bind
                    self.send(4, 0, struct.pack("=II", 0, 5))  # create_virtual_pointer
                    return

    def send(self, obj, op, args=b""):
        self.s.sendall(struct.pack("=II", obj, (8 + len(args)) << 16 | op) + args)

    def click(self, x, y):
        now = lambda: int(time.monotonic() * 1000) & 0xffffffff
        for dx in (3, 0):
            self.send(5, 1, struct.pack("=5I", now(), x + dx, y, *self.size)); self.send(5, 4); time.sleep(0.1)
        for state in (1, 0):
            self.send(5, 2, struct.pack("=3I", now(), 0x110, state)); self.send(5, 4); time.sleep(0.05)
        time.sleep(0.8)
