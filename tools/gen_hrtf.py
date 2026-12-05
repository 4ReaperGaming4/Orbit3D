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

    # Match files like H0e005a.dat, H-10e095a.dat, H40e180a.dat (any digit count).
    pattern = re.compile(r'^H(-?\d+)e(\d+)a\.dat$', re.IGNORECASE)

    # List EVERY .dat we can see, so the log shows what is really there.
    all_dats = glob.glob(os.path.join(src_dir, '**', '*.dat'), recursive=True)
    print("gen_hrtf: scanning", src_dir)
    print("gen_hrtf: total .dat files found:", len(all_dats))
    for p in all_dats[:5]:
        print("   sample:", os.path.relpath(p, src_dir))

    files = []
    skipped = []
    for path in all_dats:
        name = os.path.basename(path)
        m = pattern.match(name)
        if not m:
            skipped.append(name)
            continue
        elev, az = int(m.group(1)), int(m.group(2))
        if 0 <= az <= 180:               # compact stores the right hemisphere only
            files.append((elev, az, path))

    if skipped:
        print("gen_hrtf: skipped (name not matched):", len(skipped),
              "e.g.", skipped[:5])

    if not files:
        print("ERROR: no usable KEMAR .dat files under", src_dir)
        print("       (found", len(all_dats), "dat files but none matched H<e>e<a>a.dat)")
        sys.exit(2)

    files.sort(key=lambda t: (t[0], t[1]))

    left_all, right_all, points = [], [], []
    for idx, (elev, az, path) in enumerate(files):
        with open(path, 'rb') as f:
            raw = f.read()
        count = (len(raw) // 2)
        vals = struct.unpack('>%dh' % count, raw[:count * 2])   # big-endian int16

        taps = min(NTAPS, count // 2)
        left  = list(vals[0:2 * taps:2])                        # even = left ear
        right = list(vals[1:2 * taps:2])                        # odd  = right ear

        # Pad short responses with zeros so every entry is exactly NTAPS long.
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
