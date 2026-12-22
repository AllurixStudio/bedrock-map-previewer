// Matching format: src/render/face_codec.cpp. Each 128-face group starts on
// a word boundary. The palette is shared by the entire page.
uvec3 decodeFace(uint base, uint index) {
    uint header = base + 1u + (index / 128u) * 2u;
    uint meta = READ_WORD(header);
    uint width = (meta >> 24u) & 63u;
    uint bit = (index & 127u) * width;
    uint start = base + READ_WORD(header + 1u) + (bit >> 5u);
    uint shift = bit & 31u;
    uint value = READ_WORD(start) >> shift;
    if (shift + width > 32u)
        value |= READ_WORD(start + 1u) << (32u - shift);
    value &= 0xffffffffu >> (32u - width);
    bool localCell = (meta & 0x80000000u) == 0u;
    uint cell = localCell ? (meta & 0xffffffu) | (value & 15u) | ((value & 0xf0u) << 4u) | ((value & 0xf00u) << 8u)
                          : (value & 63u) | ((value & 0xfffc0u) << 2u);
    uint entry = base + READ_WORD(base) + (value >> (localCell ? 12u : 20u)) * 2u;
    uint shape = READ_WORD(entry);
    return uvec3(cell | (shape & 0xff000000u), shape & 0xffffffu, READ_WORD(entry + 1u));
}
#undef READ_WORD
