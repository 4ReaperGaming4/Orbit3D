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
    pattern = re.compile(r'^H(-?\d+)e(\d+)a\.dat$', re.IGNORECASE)

    files = []
    for path in glob.glob(os.path.join(src_dir, '**', '*.dat'), recursive=True):
        m = pattern.match(os.path.basename(path))
        if not m:
            continue
        elev, az = int(m.group(1)), int(m.group(2))
        if 0 <= az <= 180:               # compact stores the right hemisphere only
            files.append((elev, az, path))

    if not files:
        print("ERROR: no KEMAR .dat files found under", src_dir)
        sys.exit(2)

    files.sort(key=lambda t: (t[0], t[1]))

    left_all, right_all, points = [], [], []
    for idx, (elev, az, path) in enumerate(files):
        with open(path, 'rb') as f:
            raw = f.read()
        count = (len(raw) // 2)
        vals = struct.unpack('>%dh' % count, raw[:count * 2])   # big-endian int16
        left  = vals[0:2 * NTAPS:2]                             # even = left ear
        right = vals[1:2 * NTAPS:2]                             # odd  = right ear
        if len(left) < NTAPS or len(right) < NTAPS:
            print("ERROR: short file", path)
            sys.exit(3)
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

    print("Generated", out_cpp, "points:", len(points),
          "taps/ear:", NTAPS, "floats:", len(left_all))

if __name__ == '__main__':
    main()
