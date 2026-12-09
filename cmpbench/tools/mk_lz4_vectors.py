"""Writes vec_<id>.bin: reference LZ4 blocks (python-lz4 = the official LZ4 library) of every data_<id>.bin,
fast and HC 9, at block sizes 1K..256K. Read by host_test.c. Run in the folder holding data_*.bin."""
import glob, struct, lz4.block
for path in sorted(glob.glob('data_*.bin')):
    did = path[5:-4]
    data = open(path, 'rb').read()
    out = bytearray()
    for hc in (0, 1):
        for bs in (1024, 4096, 16384, 65536, 262144):
            for o in range(0, len(data), bs):
                blk = data[o:o + bs]
                c = lz4.block.compress(blk, mode='high_compression' if hc else 'default', compression=9, store_size=False)
                out += struct.pack('<4I', hc, bs, o, len(c)) + c
    open('vec_%s.bin' % did, 'wb').write(out)
    print(did, len(out))
