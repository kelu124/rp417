# E28 stream suite — 2026-12-03T23:37:54 — git 546ecb6+dirty

| test | outcome | key numbers |
|---|---|---|
| `test_enumerates_high_speed` | passed | node=1-5.4.1, speed=480, bcdUSB=2.00, endpoints=['0x1', '0x81', '0x3', '0x84', '0x5', '0x86'] |
| `test_firmware_banner` | passed | banner=['flash: reset', 'SystemClk:192000000', 'V3F SystemCoreClk:48000000', 'rp417 E28 DVP->USBHS stream, build Dec  3 2026 22:01:45', 'rp417 USBHS_PLL LOCKED after 1170 polls (PLLCFGR2 0008072b)'] |
| `test_rp_firmware_status` | passed | status=['ch32 power on  +3V3_CH 3.30 V  VSYS 5.10 V', 'usb_sel usb  cap_sel rp  programmer idle', 'si5351 reg0 113  clk0 0  clk1 0  clk2 0  oe 0'] |
| `test_rp_counter_pclk[1000000.0]` | passed | requested=1000000.0, set=1000000.0, measured=1000000.0, ppm=0.0 |
| `test_rp_counter_pclk[10000000.0]` | passed | requested=10000000.0, set=10000000.0, measured=9999940.0, ppm=-5.999999999950489 |
| `test_rp_counter_pclk[20500000.0]` | passed | requested=20500000.0, set=20490928.495, measured=20490770.0, ppm=-7.734886198096369 |
| `test_usb_ceiling_gen[2048]` | passed | burst=2048, rate=31.59751742808627, samples=33554432, bad=0, high=0, got=67108864, expect=67108864, err=None, device={'sent': 32768} |
| `test_usb_ceiling_gen[8192]` | passed | burst=8192, rate=39.54144479719278, samples=33554432, bad=0, high=0, got=67108864, expect=67108864, err=None, device={'sent': 8192} |
| `test_usb_ceiling_gen[16384]` | passed | burst=16384, rate=42.17257102067357, samples=33554432, bad=0, high=0, got=67108864, expect=67108864, err=None, device={'sent': 4096} |
| `test_usb_ceiling_gen[32768]` | passed | burst=32768, rate=43.2773149933484, samples=33554432, bad=0, high=0, got=67108864, expect=67108864, err=None, device={'sent': 2048} |
| `test_usb_ceiling_gen[63488]` | passed | burst=63488, rate=43.975789927626096, samples=33553408, bad=0, high=0, got=67106816, expect=67106816, err=None, device={'sent': 1057} |
| `test_usb_gen_long` | passed | burst=32768, rate=43.20065466621499, samples=268435456, bad=0, high=0, got=536870912, expect=536870912, err=None, device={'sent': 16384} |
| `test_dvp_stream_rate[1000000.0]` | passed | hz=1000000.0, pclk=1000000.0, burst=32768, chunk=4096, rate=2.000056763261789, samples=5996544, bad=0, high=0, got=11993088, expect=11993088, err=None, device={'state': 'OK', 'done': 1464, 'sent': 1464, 'maxbacklog': 1, 'slots': 48} |
| `test_dvp_stream_rate[5000000.0]` | passed | hz=5000000.0, pclk=5000000.0, burst=32768, chunk=4096, rate=10.000188007006829, samples=9998336, bad=0, high=0, got=19996672, expect=19996672, err=None, device={'state': 'OK', 'done': 2441, 'sent': 2441, 'maxbacklog': 2, 'slots': 48} |
| `test_dvp_stream_rate[10000000.0]` | passed | hz=10000000.0, pclk=10000000.0, burst=32768, chunk=4096, rate=20.00454604857228, samples=19996672, bad=0, high=0, got=39993344, expect=39993344, err=None, device={'state': 'OK', 'done': 4882, 'sent': 4882, 'maxbacklog': 3, 'slots': 48} |
| `test_dvp_stream_rate[15000000.0]` | passed | hz=15000000.0, pclk=15000000.0, burst=32768, chunk=4096, rate=30.004015536323042, samples=29999104, bad=0, high=0, got=59998208, expect=59998208, err=None, device={'state': 'OK', 'done': 7324, 'sent': 7324, 'maxbacklog': 8, 'slots': 48} |
| `test_dvp_stream_rate[18750000.0]` | passed | hz=18750000.0, pclk=18750000.0, burst=32768, chunk=4096, rate=37.50011624792036, samples=37498880, bad=0, high=0, got=74997760, expect=74997760, err=None, device={'state': 'OK', 'done': 9155, 'sent': 9155, 'maxbacklog': 9, 'slots': 48} |
| `test_dvp_stream_rate[20000000.0]` | passed | hz=20000000.0, pclk=20000000.0, burst=32768, chunk=4096, rate=40.01000675500985, samples=39997440, bad=0, high=0, got=79994880, expect=79994880, err=None, device={'state': 'OK', 'done': 9765, 'sent': 9765, 'maxbacklog': 10, 'slots': 48} |
| `test_dvp_stream_rate[20500000.0]` | passed | hz=20500000.0, pclk=20500000.0, burst=32768, chunk=4096, rate=40.98821298525809, samples=40996864, bad=0, high=0, got=81993728, expect=81993728, err=None, device={'state': 'OK', 'done': 10009, 'sent': 10009, 'maxbacklog': 15, 'slots': 48} |
| `test_dvp_max_rate` | passed | max_clean_pclk=21500000.0, max_clean_MBps=43.0 |
| `test_dvp_chunk_sizes[256]` | passed | complete=True, hz=10000000.0, pclk=10000000.0, burst=32768, chunk=256, rate=20.010143043170345, samples=9999872, bad=0, high=0, got=19999744, expect=19999744, err=None, device={'state': 'OK', 'done': 39062, 'sent': 39062, 'maxbacklog': 73, 'slots': 768} |
| `test_dvp_chunk_sizes[512]` | passed | complete=True, hz=10000000.0, pclk=10000000.0, burst=32768, chunk=512, rate=20.007661233681475, samples=9999872, bad=0, high=0, got=19999744, expect=19999744, err=None, device={'state': 'OK', 'done': 19531, 'sent': 19531, 'maxbacklog': 34, 'slots': 384} |
| `test_dvp_chunk_sizes[1024]` | passed | complete=True, hz=10000000.0, pclk=10000000.0, burst=32768, chunk=1024, rate=20.01079118441574, samples=9999360, bad=0, high=0, got=19998720, expect=19998720, err=None, device={'state': 'OK', 'done': 9765, 'sent': 9765, 'maxbacklog': 18, 'slots': 192} |
| `test_dvp_chunk_sizes[2048]` | passed | complete=True, hz=10000000.0, pclk=10000000.0, burst=32768, chunk=2048, rate=20.008626299717857, samples=9998336, bad=0, high=0, got=19996672, expect=19996672, err=None, device={'state': 'OK', 'done': 4882, 'sent': 4882, 'maxbacklog': 9, 'slots': 96} |
| `test_dvp_chunk_sizes[4096]` | passed | complete=True, hz=10000000.0, pclk=10000000.0, burst=32768, chunk=4096, rate=20.006944432649945, samples=9998336, bad=0, high=0, got=19996672, expect=19996672, err=None, device={'state': 'OK', 'done': 2441, 'sent': 2441, 'maxbacklog': 3, 'slots': 48} |
| `test_dvp_burst_sizes[8192]` | passed | complete=True, hz=18750000.0, pclk=18750000.0, burst=8192, chunk=4096, rate=37.50377712923406, samples=37498880, bad=0, high=0, got=74997760, expect=74997760, err=None, device={'state': 'OK', 'done': 9155, 'sent': 9155, 'maxbacklog': 6, 'slots': 48} |
| `test_dvp_burst_sizes[16384]` | passed | complete=True, hz=18750000.0, pclk=18750000.0, burst=16384, chunk=4096, rate=37.50199237559777, samples=37498880, bad=0, high=0, got=74997760, expect=74997760, err=None, device={'state': 'OK', 'done': 9155, 'sent': 9155, 'maxbacklog': 17, 'slots': 48} |
| `test_dvp_burst_sizes[32768]` | passed | complete=True, hz=18750000.0, pclk=18750000.0, burst=32768, chunk=4096, rate=37.500030288345194, samples=37498880, bad=0, high=0, got=74997760, expect=74997760, err=None, device={'state': 'OK', 'done': 9155, 'sent': 9155, 'maxbacklog': 9, 'slots': 48} |
| `test_dvp_burst_sizes[65024]` | passed | complete=True, hz=18750000.0, pclk=18750000.0, burst=65024, chunk=4096, rate=37.5012971874511, samples=37498880, bad=0, high=0, got=74997760, expect=74997760, err=None, device={'state': 'OK', 'done': 9155, 'sent': 9155, 'maxbacklog': 9, 'slots': 48} |
| `test_overrun_is_reported` | passed | hz=23000000.0, pclk=23000000.0, burst=32768, chunk=4096, rate=0.8517145570017111, samples=2736128, bad=0, high=0, got=5472256, expect=91996160, err=[Errno 110] Operation timed out, device={'state': 'OVERRUN', 'done': 710, 'sent': 664, 'maxbacklog': 46, 'slots': 48} |
| `test_restart_after_overrun_and_repeat` | passed | gen_rate=43.12 |
| `test_dvp_endurance` | passed | hz=20000000.0, pclk=20000000.0, burst=32768, chunk=4096, rate=39.99833979365119, samples=599998464, bad=0, high=0, got=1199996928, expect=1199996928, err=None, device={'state': 'OK', 'done': 146484, 'sent': 146484, 'maxbacklog': 26, 'slots': 48} |
| `test_bad_commands_rejected[Z-args0-err cmd]` | passed | reply=['rp417 stream err cmd 5a len 17 id 60832'] |
| `test_bad_commands_rejected[D-args1-err chunk]` | passed | reply=['rp417 stream err chunk 100 id 60834'] |
| `test_bad_commands_rejected[D-args2-err chunk]` | passed | reply=['rp417 stream err chunk 3000 id 60836'] |
| `test_bad_commands_rejected[G-args3-err gen len]` | passed | reply=['rp417 stream err gen len 1000 id 60838'] |
| `test_alignment_ab` | passed | samples=4997120, bad=225, ring_passes=25, bad_positions_mod_ring=[196599, 196600, 196601, 196602, 196603, 196604, 196605, 196606, 196607] |
