# Send CH32 commands on CDC1 (115200), wait for ok/err per command (long timeout for SD).
import time, serial, sys
from serial.tools import list_ports
P=lambda i:[p.device for p in list_ports.comports() if p.vid==0x1209 and p.pid==1 and p.location.endswith(":1.%d"%i)][0]
br=serial.Serial(P(2),115200,timeout=0.1); time.sleep(0.2); br.reset_input_buffer()
for c in sys.argv[1:]:
    br.write((c+"\n").encode()); t=time.time(); buf=b""
    while time.time()-t < 30:
        buf+=br.read(4096)
        if b"\nok" in buf or b"err" in buf: time.sleep(0.05); buf+=br.read(4096); break
    print(f"[{time.time()-t:5.2f}s] > {c}\n" + buf.decode(errors="replace").replace("\r",""))
