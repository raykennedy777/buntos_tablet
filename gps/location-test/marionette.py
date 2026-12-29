"""The small part of Firefox's remote protocol that apps.py needs. Firefox: --marionette --remote-allow-system-access"""
import json, socket, time


class Firefox:
    def __init__(self, port=2828, seconds=30):
        end = time.time() + seconds
        while True:
            try:
                self.s = socket.create_connection(("127.0.0.1", port), 30)
                break
            except OSError:
                if time.time() > end:
                    raise
                time.sleep(0.1)
        self.n = 0
        self.read()
        self.call("WebDriver:NewSession", {"capabilities": {"alwaysMatch": {"unhandledPromptBehavior": "ignore"}}})
        self.call("Marionette:SetContext", {"value": "chrome"})

    def read(self):
        size = b""
        while (c := self.s.recv(1)) != b":":
            if not c:
                raise OSError("Firefox has gone")
            size += c
        data = b""
        while len(data) < int(size):
            data += self.s.recv(int(size) - len(data))
        return json.loads(data)

    def call(self, name, args):
        self.n += 1
        m = json.dumps([0, self.n, name, args]).encode()
        self.s.sendall(b"%d:%s" % (len(m), m))
        _, _, error, result = self.read()
        if error:
            raise RuntimeError(error["message"])
        return result

    def js(self, script, *args):
        """Runs in the window of the browser itself, not in a page."""
        return self.call("WebDriver:ExecuteScript", {"script": script, "args": list(args), "newSandbox": True})["value"]
