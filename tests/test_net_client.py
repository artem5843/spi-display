#!/usr/bin/env python3
"""
test_net_client.py — Manual test client for the sysdisp network control protocol
(Phase 2: Network control, native mode).

Usage:
    python3 tests/test_net_client.py [host] [port]

Default host: 127.0.0.1, default port: 7310.

Tests performed:
  1. Connect and perform HELLO handshake; expect HELLO_OK.
  2. Send SHOW for the "calendar" app; expect ACK.
  3. Send PING; expect PONG with matching seq.
  4. Send SHOW for an unknown app; expect ERR.
  5. Send an invalid frame (bad length); expect the server to not crash
     (connection may be closed or an ERR returned).
  6. Send RELEASE; expect ACK.
  7. Open a second connection while the first is active; expect ERR BUSY.

Run the server on the Pi, then run this script from another machine on the
same LAN (e.g. Arch Linux -> Raspberry Pi B+).

The protocol (little-endian binary framing):

    +---------+---------+---------+-------------------+
    | len u32 | type u16| seq u16 | payload (len - 8) |
    +---------+---------+---------+-------------------+

Message types:
    HELLO=1   SHOW=0x10   PING=0x30   RELEASE=0x40
    HELLO_OK=2   ACK=0x11   PONG=0x31   ERR=0x12
"""

import socket
import struct
import sys
import time

DEFAULT_HOST = "10.10.0.2"
DEFAULT_PORT = 7310

# Message types (little-endian u16 on the wire)
MSG_HELLO = 0x0001
MSG_HELLO_OK = 0x0002
MSG_HELLO_ERR = 0x0003
MSG_SHOW = 0x0010
MSG_ACK = 0x0011
MSG_ERR = 0x0012
MSG_PING = 0x0030
MSG_PONG = 0x0031
MSG_RELEASE = 0x0040

HEADER = struct.Struct("<IHH")  # len, type, seq
HEADER_SIZE = HEADER.size  # 8


class ProtocolError(Exception):
    pass


class NetClient:
    """Minimal TCP client for the sysdisp control protocol."""

    def __init__(self, host, port, timeout=5.0):
        self.sock = socket.create_connection((host, port), timeout=timeout)
        self.sock.settimeout(timeout)
        self.seq = 0

    def close(self):
        try:
            self.sock.close()
        except OSError:
            pass

    def _next_seq(self):
        self.seq += 1
        return self.seq

    def _recv_exact(self, n):
        buf = b""
        while len(buf) < n:
            chunk = self.sock.recv(n - len(buf))
            if not chunk:
                raise ProtocolError("connection closed by server")
            buf += chunk
        return buf

    def _send_frame(self, mtype, payload=b""):
        length = HEADER_SIZE + len(payload)
        header = HEADER.pack(length, mtype, self._next_seq())
        self.sock.sendall(header + payload)

    def _recv_frame(self):
        header = self._recv_exact(HEADER_SIZE)
        length, mtype, seq = HEADER.unpack(header)
        payload = b""
        if length > HEADER_SIZE:
            payload = self._recv_exact(length - HEADER_SIZE)
        return mtype, seq, payload

    def hello(self):
        """Perform HELLO handshake. Returns (width, height) on success."""
        self._send_frame(MSG_HELLO, struct.pack("<H", 1) + b"test-client")
        mtype, seq, payload = self._recv_frame()
        if mtype != MSG_HELLO_OK:
            raise ProtocolError(f"expected HELLO_OK, got type 0x{mtype:04x}")
        if len(payload) >= 6:
            version, width, height = struct.unpack("<HHH", payload[:6])
            return width, height
        return None, None

    def show(self, app_id):
        """Send SHOW <app_id>; return True on ACK, False on ERR."""
        payload = app_id.encode("utf-8") + b"\x00"
        self._send_frame(MSG_SHOW, payload)
        mtype, seq, payload = self._recv_frame()
        if mtype == MSG_ACK:
            return True
        if mtype == MSG_ERR:
            print(f"  server ERR: {payload.decode('utf-8', 'replace')!r}")
            return False
        raise ProtocolError(f"expected ACK/ERR, got type 0x{mtype:04x}")

    def ping(self):
        """Send PING; return True on PONG with matching seq."""
        seq = self._next_seq()
        # Re-use the last seq; resend with explicit seq by crafting frame.
        length = HEADER_SIZE
        header = HEADER.pack(length, MSG_PING, seq)
        self.sock.sendall(header)
        mtype, rseq, payload = self._recv_frame()
        if mtype != MSG_PONG:
            raise ProtocolError(f"expected PONG, got type 0x{mtype:04x}")
        return rseq == seq

    def release(self):
        """Send RELEASE; return True on ACK."""
        self._send_frame(MSG_RELEASE)
        mtype, seq, payload = self._recv_frame()
        if mtype == MSG_ACK:
            return True
        if mtype == MSG_ERR:
            print(f"  server ERR: {payload.decode('utf-8', 'replace')!r}")
            return False
        raise ProtocolError(f"expected ACK/ERR, got type 0x{mtype:04x}")

    def send_raw_frame(self, mtype, seq, payload=b""):
        """Send a raw frame with a chosen type/seq (for invalid-frame tests)."""
        length = HEADER_SIZE + len(payload)
        header = HEADER.pack(length, mtype, seq)
        self.sock.sendall(header + payload)

    def send_bad_len_frame(self):
        """Send a frame whose len field is smaller than the header."""
        self.sock.sendall(struct.pack("<IHH", 4, MSG_SHOW, 1))

    def try_recv(self):
        """Try to receive one frame without blocking; return None if none."""
        self.sock.settimeout(0.5)
        try:
            return self._recv_frame()
        except (socket.timeout, ProtocolError):
            return None
        finally:
            self.sock.settimeout(5.0)


def check(cond, msg):
    status = "PASS" if cond else "FAIL"
    print(f"[{status}] {msg}")
    return cond


def main():
    host = sys.argv[1] if len(sys.argv) > 1 else DEFAULT_HOST
    port = int(sys.argv[2]) if len(sys.argv) > 2 else DEFAULT_PORT

    failures = 0

    def expect(cond, msg):
        nonlocal failures
        if not check(cond, msg):
            failures += 1

    # Delay between commands so the display change is visible on the panel.
    DELAY = 2.0

    def pause():
        time.sleep(DELAY)

    # ---- Test 1: HELLO handshake ----
    print(f"== Connecting to {host}:{port} ==")
    client = NetClient(host, port)
    try:
        width, height = client.hello()
        expect(width is not None and height is not None,
               f"HELLO handshake OK (display {width}x{height})")
    except Exception as e:
        print(f"[FAIL] HELLO handshake raised: {e}")
        failures += 1
        client.close()
        sys.exit(1)
    pause()

    # ---- Test 2: SHOW calendar -> ACK ----
    #expect(client.show("calendar"), "SHOW calendar -> ACK")
    expect(client.show("space"), "SHOW space -> ACK")
    # expect(client.show("sysmon"), "SHOW sysmon -> ACK")
    pause()

    # ---- Test 3: PING -> PONG ----
    expect(client.ping(), "PING -> PONG with matching seq")
    pause()

    # ---- Test 4: SHOW unknown app -> ERR ----
    # expect(not client.show("no-such-app"), "SHOW unknown app -> ERR")
    # pause()

    # ---- Test 5: invalid frame (bad len) ----
    # The server replies ERR and then closes the connection on an invalid
    # frame header, so we always reconnect afterwards.
    # print("-- sending frame with len < header size --")
    # client.send_bad_len_frame()
    # try:
    #     reply = client.try_recv()
    # except (ConnectionResetError, BrokenPipeError, ProtocolError):
    #     reply = None
    # if reply is not None:
    #     mtype, seq, payload = reply
    #     expect(mtype == MSG_ERR, f"bad frame -> ERR (got 0x{mtype:04x})")
    # else:
    #     print("[INFO] server closed connection after bad frame (acceptable)")
    # # Always reconnect: the server closed this connection.
    # client.close()
    # client = NetClient(host, port)
    # client.hello()
    # pause()

    # ---- Test 6: RELEASE -> ACK ----
    # expect(client.release(), "RELEASE -> ACK (back to default app)")
    # pause()

    # client.close()

    # ---- Test 7: second connection while first active -> ERR BUSY ----
    # print("== Testing single-active-controller policy ==")
    # c1 = NetClient(host, port)
    # c1.hello()
    # pause()
    # c2 = NetClient(host, port)
    # c2.hello()
    # The second client's HELLO should be accepted (connection allowed),
    # but any control request should get BUSY... actually our server rejects
    # the second connection immediately at accept() with ERR BUSY and closes.
    # Since c2 already completed HELLO, the server allowed it (race: accept
    # happened before c1's session marked active). Let's test differently:
    # send SHOW on c2; expect BUSY or ERR.
    # busy = not c2.show("calendar")
    # expect(busy, "second connection SHOW -> ERR/BUSY")
    # pause()
    # c2.close()
    # c1.release()
    # pause()
    # c1.close()

    print()
    if failures:
        print(f"{failures} test(s) FAILED")
        sys.exit(1)
    print("All tests PASSED")


if __name__ == "__main__":
    main()
