# Fake serialosc + grid for the headless test: answers /serialosc/list, acts as a "monome 128" on port 14500,
# records /sys/* and LED maps, and presses keys on request (a line "key x y s" on stdin... here: scripted).
import threading, time, json, sys
from pythonosc import dispatcher, osc_server, udp_client
log = {'sys': [], 'maps': {}, 'host_port': None}
def list_handler(addr, host, port):
    log['host_port'] = port
    udp_client.SimpleUDPClient(host, port).send_message('/serialosc/device', ['m0000001', 'monome 128', 14500])
d1 = dispatcher.Dispatcher(); d1.map('/serialosc/list', list_handler); d1.map('/serialosc/notify', lambda *a: None)
d2 = dispatcher.Dispatcher()
d2.map('/sys/*', lambda addr, *a: log['sys'].append([addr] + list(a)))
def led_map(addr, xo, yo, *lv): log['maps'][f'{xo},{yo}'] = list(lv)
d2.map('/bxl/grid/led/level/map', led_map)
s1 = osc_server.ThreadingOSCUDPServer(('127.0.0.1', 12002), d1); s2 = osc_server.ThreadingOSCUDPServer(('127.0.0.1', 14500), d2)
threading.Thread(target=s1.serve_forever, daemon=True).start(); threading.Thread(target=s2.serve_forever, daemon=True).start()
# script: wait for the plugin, press PLAY on lane 2 (x 0, y 3) after 1.5 s, dump the log at 3.5 s
time.sleep(1.5)
if log['host_port']:
    c = udp_client.SimpleUDPClient('127.0.0.1', log['host_port'])
    c.send_message('/bxl/grid/key', [0, 3, 1]); time.sleep(0.05); c.send_message('/bxl/grid/key', [0, 3, 0])
time.sleep(2.0)
json.dump(log, open('fake_grid_log.json', 'w')); print('fake serialosc done', file=sys.stderr)
