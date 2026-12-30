# SPDX-License-Identifier: GPL-3.0-or-later
# Imita el servidor xEventRecorder de la HMI (puerto 31337) para probar mmi_ruleta en el PC.
import socket, sys, time
time.sleep(float(sys.argv[1]) if len(sys.argv) > 1 else 2)
s = socket.socket(); s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
s.bind(('127.0.0.1', 31337)); s.listen(1); c, _ = s.accept(); f = c.makefile('rw', newline='\n')
assert f.readline() == 'start\n'
t = 1000
def ev(clase, *x):
    global t
    t += 100; f.write('event,de.audi.atip.hmi.event.%s,%d,%d,0,%d,%s\r\n' % (clase, t, t + 1, t, ','.join(map(str, x)))); f.flush(); time.sleep(.1)
f.write('REQUEST-OK\r\n'); f.flush()
for _ in range(5): ev('WheelButtonEvent', 1000, 10403, 1, 1)
for _ in range(2): ev('WheelButtonEvent', 1000, 10403, 0, 1)
ev('WheelButtonEvent', 1000, 10403, 0, 2)
for _ in range(3): ev('KeyEvent', 1001, 10401); ev('KeyEvent', 1001, 10402)
print('servidor:', [f.readline().strip() for _ in range(2)])
