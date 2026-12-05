#!/usr/bin/env python3
# Converts the MIT KEMAR compact HRTF .wav files into a single C++ source
# file compiled into Orbit3D. Run automatically by CMake at configure time.
import os, re, struct, sys

NTAPS = 128  # 128 samples per ear in the compact set

def read_wav_stereo(path):
    """Return (left[], right[]) int16 lists from a 2-channel PCM WAV."""
    with open(path, 'rb') as f:
        data = f.read()

    # Scan for the 'data' chunk so we don't assume a fixed 44-byte header.
    idx = data.find(b'data')
    if idx < 0:
        raise ValueError("no 'data' chunk in " + path)

    chunk_size  = struct.unpack_from('<I', data, idx + 4)[0]
    audio_start = idx + 8
    audio       = data[audio_start : audio_start + chunk_size]

    # Little-endian int16, interleaved stereo: L0 R0 L1 R1 ...
    total = len(audio) // 2
    vals  = struct.unpack('<%dh' % total, audio[:total * 2])

    return list(vals[0::2]), list(vals[1::2])   # left, right

def main():
    if len(sys.argv) < 3:
        print("usage: gen_hrtf.py <kemar_root_dir> <out_cpp>")
        sys.exit(1)

    src_dir, out_cpp = sys.argv[1], sys.argv[2]

    # Match H<elev>e<az>a.wav anywhere in the tree.
    name_re = re.compile(r'^H(-?\d+)e(\d+)a\.wav$', re.IGNORECASE)

    print("gen_hrtf: scanning", src_dir)

    candidates = []
    for root, _dirs, files in os.walk(src_dir):
        for name in files:
            m = name_re.match(name)
            if m:
                elev, az = int(m.group(1)), int(m.group(2))
                if 0 <= az <= 180:          # compact stores right hemisphere only
                    candidates.append((elev, az, os.path.join(root, name)))

    print("gen_hrtf: matched", len(candidates), "HRTF files")

    if not candidates:
        print("ERROR: no usable KEMAR .wav files under", src_dir)
        sys.exit(2)

    candidates.sort(key=lambda t: (t[0], t[1]))

    left_all, right_all, points = [], [], []
    for elev, az, path in candidates:
        try:
            left, right = read_wav_stereo(path)
        except Exception as e:
            print("WARNING: skipping", path, "-", e)
            continue

        # Pad or trim to exactly NTAPS.
        while len(left)  < NTAPS: left.append(0)
        while len(right) < NTAPS: right.append(0)

        offset = len(points) * NTAPS
        left_all.extend(left[:NTAPS])
        right_all.extend(right[:NTAPS])
        points.append((elev, az, offset))

    if not points:
        print("ERROR: failed to decode any WAV files")
        sys.exit(3)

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
