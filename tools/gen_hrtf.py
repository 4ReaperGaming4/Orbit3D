#!/usr/bin/env python3
# Converts the MIT KEMAR "compact" HRTF .dat files into a single C++ source
# file compiled into Orbit3D. Run automatically by CMake at configure time.
import os, re, struct, sys, glob

NTAPS = 128  # compact responses are 128 samples per ear

def main():
    if len(sys.argv) < 3:
        print("usage: gen_hrtf.py <kemar_root_dir> <out_cpp>")
        sys.exit(1)

    src_dir, out_cpp = sys.argv[1], sys.argv[2]

    # --- Full diagnostic: print the ENTIRE extracted tree, with sizes. --------
    print("gen_hrtf: scanning", src_dir)
    everything = []
    for root, dirs, files in os.walk(src_dir):
        for name in files:
            full = os.path.join(root, name)
            everything.append(full)
    print("gen_hrtf: total files of ANY kind under kemar:", len(everything))
    for p in everything[:40]:
        try:
            size = os.path.getsize(p)
        except OSError:
            size = -1
        print("   file:", os.path.relpath(p, src_dir), "(", size, "bytes )")
    if len(everything) > 40:
        print("   ... and", len(everything) - 40, "more")

    # --- Match the compact HRTF files by NAME, anywhere in the tree. ----------
    # Real names look like H0e005a.dat, H-10e095a.dat, H40e180a.dat.
    name_re = re.compile(r'^H(-?\d+)e(\d+)a\.dat$', re.IGNORECASE)

    candidates = []
    for full in everything:
        m = name_re.match(os.path.basename(full))
        if m:
            elev, az = int(m.group(1)), int(m.group(2))
            if 0 <= az <= 180:
                candidates.append((elev, az, full))

    # Fallback 1: accept ANY file that starts with H and ends in .dat.
    if not candidates:
        loose = re.compile(r'^H.*\.dat$', re.IGNORECASE)
        for full in everything:
            if loose.match(os.path.basename(full)):
                print("   loose-match:", os.path.relpath(full, src_dir))

    if not candidates:
        print("ERROR: no usable KEMAR .dat files under", src_dir)
        print("       Read the 'file:' lines above to see the real names/paths.")
        sys.exit(2)

    candidates.sort(key=lambda t: (t[0], t[1]))
    print("gen_hrtf: matched", len(candidates), "HRTF files")

    left_all, right_all, points = [], [], []
    for idx, (elev, az, path) in enumerate(candidates):
        with open(path, 'rb') as f:
            raw = f.read()
        count = len(raw) // 2
        vals = struct.unpack('>%dh' % count, raw[:count * 2])   # big-endian int16

        taps = min(NTAPS, count // 2)
        left  = list(vals[0:2 * taps:2])                        # even = left ear
        right = list(vals[1:2 * taps:2])                        # odd  = right ear
        while len(left)  < NTAPS: left.append(0)
        while len(right) < NTAPS: right.append(0)

        left_all.extend(left[:NTAPS])
        right_all.extend(right[:NTAPS])
        points.append((elev, az, idx * NTAPS))

    os.makedirs(os.path.dirname(out_cpp), exist_ok=True)
    with open(out_cpp, 'w') as o:
        o.write('// Auto-generated from MIT KEMAR compact HRTF data. Do not edit.\n')
        o.write('// HRTF data (c) 1994 MIT Media Laboratory, Bill Gardner & Keith\n')
        o.write('// Martin. Free for commercial use provided the authors are cited.\n')
        o.write('#include "HRTFData.h"\n\n')
        o.write('namespace hrtf {\n')
        o.write('const int kNumTaps = %d;\n' % NTAPS)
        o.write('const int kNumPoints = %d;\n' % len(points))
        o.write('const Point kPoints[] = {\n')
        for elev, az, off in points:
            o.write('  {%d,%d,%d},\n' % (elev, az, off))
        o.write('};\n')

        def write_arr(name, data):
            inv = 1.0 / 32768.0
            o.write('const float %s[] = {\n' % name)
            line = []
            for v in data:
                line.append('%.7ff' % (v * inv))
                if len(line) == 8:
                    o.write(','.join(line) + ',\n')
                    line = []
            if line:
                o.write(','.join(line) + '\n')
            o.write('};\n')

        write_arr('kLeft', left_all)
        write_arr('kRight', right_all)
        o.write('} // namespace hrtf\n')

    print("gen_hrtf: SUCCESS -", len(points), "points,", NTAPS, "taps/ear")

if __name__ == '__main__':
    main()
