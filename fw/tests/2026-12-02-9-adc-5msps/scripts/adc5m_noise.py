import sys, statistics; sys.argv = ["x"]; sys.path.insert(0, "fw/tools/bringup")
exec(open("fw/tools/bringup/adc5m.py").read().split('print(q(br, "ver")')[0])
q(con, "hv off")
for code in (300, 2048, 3800):
    q(br, f"dac 1 {code:x} 0"); time.sleep(0.02); out = []
    for name, args in (("ref 12M 239.5", "4 3 7 800 0 1"), ("HCLK/2 48M 1.5 (3.43M)", "4 0 0 800 0 1"), ("HCLK/2 48M 7.5 (2.4M)", "4 0 1 800 0 1"),
                       ("80M 3.5 (5.0M)", "4 1 5 800 0 d"), ("80M 5.5 (4.4M)", "4 1 7 800 0 d"), ("80M 13.5 (3.08M)", "4 1 2 800 0 9"),
                       ("60M 3.5 (3.75M)", "4 3 5 800 0 d"), ("80M 3.5 again", "4 1 5 800 0 d")):
        st, _ = run(args); v = dump(0x800); out.append(f"{name} {statistics.mean(v):.1f}/{statistics.pstdev(v):.2f}")
    print(f"code {code}: " + " | ".join(out), flush=True)
q(br, "dac off"); q(con, "hv z")
