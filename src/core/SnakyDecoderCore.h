#pragma once
// Decodificador de video .snaky compartido por libsnaky_plugin (VLC) y SnakyMF.
// Reconstruido a partir de los binarios; los nombres de campos siguen a SnakyDecoder
// y AdpcmDecoder del código del motor.
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>

#include "../third_party/stb_image.h"

#pragma pack(push, 1)
struct SnakyHeader {
    char magic[4];             // "SNKY"
    uint16_t version = 0;      // >= 0x0200: bloques zlib, >= 0x0300: macrobloques
    uint16_t width = 0;
    uint16_t height = 0;
    uint8_t fps = 24;
    uint8_t format = 0;        // 1 = RGB444, 2 = RGB24, 3 = YUV420, otro = RGB565
    uint32_t totalFrames = 0;
    uint16_t audioRate = 0;
    uint8_t channels = 0;
    uint8_t audioFormat = 0;   // 1 = PCM16, 2 = IMA ADPCM
    uint32_t offsets[3];
    // hasta aquí, los 32 bytes del archivo
    bool isZlib = false;
    bool isV3 = false;
    bool hasAudio = false;
};
#pragma pack(pop)

class SnakyDecoderCore {
public:
    struct AdpcmState {
        int32_t predictor = 0;
        int32_t stepIndex = 0;
    };

    SnakyHeader header;

    std::vector<uint8_t> bgraBuffer;       // cuadro actual, 32 bits
    std::vector<uint8_t> yuvBuffer;        // planos Y, U, V
    std::vector<uint8_t> compressedBuf;
    std::vector<uint8_t> uncompressedBuf;

    AdpcmState adpcmState;
    AdpcmState adpcmStateR;

    bool parseHeader(const uint8_t* data, size_t size) {
        if (size < 32) return false;
        if (memcmp(data, "SNKY", 4) != 0) return false;
        memcpy(header.magic, data, 4);
        header.version = *(const uint16_t*)(data + 4);
        header.isZlib = header.version >= 0x0200;
        header.isV3 = header.version >= 0x0300;
        header.width = *(const uint16_t*)(data + 6);
        header.height = *(const uint16_t*)(data + 8);
        header.fps = data[10];
        header.format = data[11];
        header.totalFrames = *(const uint32_t*)(data + 12);
        header.audioRate = *(const uint16_t*)(data + 16);
        header.channels = data[18];
        header.audioFormat = data[19];
        memcpy(header.offsets, data + 20, 12);
        if (header.fps == 0) header.fps = 24;
        header.hasAudio = header.audioFormat == 1 || header.audioFormat == 2;
        if (header.width > 0 && header.height > 0) {
            bgraBuffer.resize(header.width * header.height * 4, 0);
        }
        return header.width > 0 && header.height > 0;
    }

    void reset() {
        if (!bgraBuffer.empty()) memset(bgraBuffer.data(), 0, bgraBuffer.size());
        if (!yuvBuffer.empty()) memset(yuvBuffer.data(), 0, yuvBuffer.size());
        adpcmState = AdpcmState();
        adpcmStateR = AdpcmState();
    }

    bool decodeVideoChunk(uint8_t type, const uint8_t* payload, uint32_t size, uint32_t uncompSize) {
        if (type != 0x01 && type != 0x02) return false;
        if (bgraBuffer.empty()) return false;

        const uint8_t* data = payload;
        uint32_t dataSize = size;

        if (header.isZlib) {
            if (uncompSize == 0) return false;
            if (uncompressedBuf.size() < uncompSize) uncompressedBuf.resize(uncompSize);
            int res = stbi_zlib_decode_buffer((char*)uncompressedBuf.data(), (int)uncompSize, (const char*)payload, (int)size);
            if (res < 0) {
                res = stbi_zlib_decode_noheader_buffer((char*)uncompressedBuf.data(), (int)uncompSize, (const char*)payload, (int)size);
                if (res < 0) return false;
            }
            data = uncompressedBuf.data();
            dataSize = uncompSize;
        }

        if (type == 0x01) {
            for (size_t i = 0; i < bgraBuffer.size(); i += 4) {
                bgraBuffer[i + 0] = 0;
                bgraBuffer[i + 1] = 0;
                bgraBuffer[i + 2] = 0;
                bgraBuffer[i + 3] = 255;
            }
        }

        const uint8_t* end = data + dataSize;
        uint32_t width = header.width;
        uint32_t height = header.height;

        if (header.format == 3) {
            size_t ySize = (size_t)width * height;
            uint32_t cw = width / 2;
            uint32_t ch = height / 2;
            size_t cSize = (size_t)cw * ch;
            size_t total = ySize + cSize * 2;

            if (yuvBuffer.size() < total) {
                yuvBuffer.assign(total, 0);
            } else if (type == 0x01) {
                memset(yuvBuffer.data(), 0, total);
            }

            if (header.isV3) {
                std::vector<uint8_t> prevCopy;
                const uint8_t* prev = yuvBuffer.data();
                if (type == 0x02) {
                    prevCopy = yuvBuffer;
                    prev = prevCopy.data();
                }
                uint32_t mbW = width / 8;
                uint32_t mbH = height / 8;
                uint32_t totalMBs = mbW * mbH;
                uint32_t mb = 0;
                uint8_t* yPlane = yuvBuffer.data();
                uint8_t* uPlane = yPlane + ySize;
                uint8_t* vPlane = uPlane + cSize;
                const uint8_t* prevY = prev;
                const uint8_t* prevU = prevY + ySize;
                const uint8_t* prevV = prevU + cSize;

                while (data < end && mb < totalMBs) {
                    uint8_t op = *data++;
                    if (op == 0x01) {            // SKIP
                        if (data + 2 > end) break;
                        uint16_t count = *(const uint16_t*)data;
                        data += 2;
                        mb += count;
                    } else if (op == 0x02) {     // bloques crudos
                        if (data + 2 > end) break;
                        uint16_t count = *(const uint16_t*)data;
                        data += 2;
                        for (uint16_t i = 0; i < count && mb < totalMBs; i++, mb++) {
                            if (data + 96 > end) break;
                            uint32_t bx = (mb % mbW) * 8;
                            uint32_t by = (mb / mbW) * 8;
                            for (int r = 0; r < 8; r++) {
                                memcpy(yPlane + (by + r) * width + bx, data, 8);
                                data += 8;
                            }
                            uint32_t cx = bx / 2;
                            uint32_t cy = by / 2;
                            for (int r = 0; r < 4; r++) {
                                memcpy(uPlane + (cy + r) * cw + cx, data, 4);
                                data += 4;
                            }
                            for (int r = 0; r < 4; r++) {
                                memcpy(vPlane + (cy + r) * cw + cx, data, 4);
                                data += 4;
                            }
                        }
                    } else if (op == 0x03) {     // compensación de movimiento
                        if (data + 3 > end) break;
                        uint8_t count = data[0];
                        int8_t dx = (int8_t)data[1];
                        int8_t dy = (int8_t)data[2];
                        data += 3;
                        for (uint8_t i = 0; i < count && mb < totalMBs; i++, mb++) {
                            uint32_t bx = (mb % mbW) * 8;
                            uint32_t by = (mb / mbW) * 8;
                            int sx = std::max(0, std::min((int)bx + dx, (int)width - 8));
                            int sy = std::max(0, std::min((int)by + dy, (int)height - 8));
                            for (int r = 0; r < 8; r++) {
                                memcpy(yPlane + (by + r) * width + bx, prevY + (sy + r) * width + sx, 8);
                            }
                            uint32_t cx = bx / 2;
                            uint32_t cy = by / 2;
                            int scx = sx / 2;
                            int scy = sy / 2;
                            for (int r = 0; r < 4; r++) {
                                memcpy(uPlane + (cy + r) * cw + cx, prevU + (scy + r) * cw + scx, 4);
                                memcpy(vPlane + (cy + r) * cw + cx, prevV + (scy + r) * cw + scx, 4);
                            }
                        }
                    } else {
                        break;
                    }
                }
            } else {
                size_t pos = 0;
                while (data < end) {
                    uint8_t op = *data++;
                    if (op == 0x00) break;
                    if (op == 0x01) {
                        if (data + 2 > end) break;
                        uint16_t count = *(const uint16_t*)data;
                        data += 2;
                        pos += count;
                    } else if (op == 0x02) {
                        if (data + 2 > end) break;
                        uint16_t count = *(const uint16_t*)data;
                        data += 2;
                        if (data + count > end) break;
                        if (pos + count <= total) memcpy(yuvBuffer.data() + pos, data, count);
                        pos += count;
                        data += count;
                    } else {
                        break;
                    }
                }
            }

            const uint8_t* yPlane = yuvBuffer.data();
            const uint8_t* uPlane = yPlane + ySize;
            const uint8_t* vPlane = uPlane + cSize;
            uint8_t* dst = bgraBuffer.data();
            for (uint32_t y = 0; y < height; y++) {
                const uint8_t* yRow = yPlane + (size_t)y * width;
                const uint8_t* uRow = uPlane + (size_t)(y / 2) * cw;
                const uint8_t* vRow = vPlane + (size_t)(y / 2) * cw;
                uint8_t* out = dst + (size_t)y * width * 4;
                for (uint32_t x = 0; x < width; x++) {
                    int Y = yRow[x];
                    int U = uRow[x / 2] - 128;
                    int V = vRow[x / 2] - 128;
                    int r = Y + ((359 * V) >> 8);
                    int g = Y - ((88 * U + 183 * V) >> 8);
                    int b = Y + ((454 * U) >> 8);
                    out[x * 4 + 0] = (uint8_t)std::max(0, std::min(255, b));
                    out[x * 4 + 1] = (uint8_t)std::max(0, std::min(255, g));
                    out[x * 4 + 2] = (uint8_t)std::max(0, std::min(255, r));
                    out[x * 4 + 3] = 255;
                }
            }
            return true;
        }

        uint32_t currX = 0;
        uint32_t currY = 0;
        uint8_t* dst = bgraBuffer.data();

        auto putPixel = [&](uint8_t r, uint8_t g, uint8_t b) {
            if (currY < height && currX < width) {
                uint32_t idx = (currY * width + currX) * 4;
                dst[idx + 0] = b;
                dst[idx + 1] = g;
                dst[idx + 2] = r;
                dst[idx + 3] = 255;
            }
            currX++;
            if (currX >= width) {
                currX = 0;
                currY++;
            }
        };

        while (data < end) {
            uint8_t op = *data++;
            if (op == 0x00) break;
            if (op == 0x01) {
                if (data + 2 > end) break;
                uint16_t count = *(const uint16_t*)data;
                data += 2;
                currX += count;
                while (currX >= width) {
                    currX -= width;
                    currY++;
                }
            } else if (op == 0x02) {
                if (data + 2 > end) break;
                uint16_t count = *(const uint16_t*)data;
                data += 2;
                if (header.format == 1) {
                    for (uint32_t k = 0; k < count; k += 2) {
                        if (k + 1 < count) {
                            if (data + 3 > end) break;
                            uint8_t b0 = data[0], b1 = data[1], b2 = data[2];
                            data += 3;
                            putPixel((b0 >> 4) * 17, (b0 & 0x0F) * 17, (b1 >> 4) * 17);
                            putPixel((b1 & 0x0F) * 17, (b2 >> 4) * 17, (b2 & 0x0F) * 17);
                        } else {
                            if (data + 2 > end) break;
                            uint8_t b0 = data[0], b1 = data[1];
                            data += 2;
                            putPixel((b0 >> 4) * 17, (b0 & 0x0F) * 17, (b1 >> 4) * 17);
                        }
                    }
                } else if (header.format == 2) {
                    if (data + count * 3 > end) break;
                    for (uint32_t k = 0; k < count; k++) {
                        putPixel(data[k * 3 + 2], data[k * 3 + 1], data[k * 3 + 0]);
                    }
                    data += count * 3;
                } else {
                    if (data + count * 2 > end) break;
                    const uint16_t* src = (const uint16_t*)data;
                    for (uint32_t k = 0; k < count; k++) {
                        uint16_t c = src[k];
                        putPixel(((c >> 11) & 0x1F) * 255 / 31, ((c >> 5) & 0x3F) * 255 / 63, (c & 0x1F) * 255 / 31);
                    }
                    data += count * 2;
                }
            } else {
                break;
            }
        }
        return true;
    }

    bool decodeAudioChunk(const uint8_t* data, uint32_t size, std::vector<int16_t>& pcmOut) {
        if (!header.hasAudio || size == 0) return false;
        if (header.audioFormat == 1) {
            pcmOut.resize(size / 2);
            memcpy(pcmOut.data(), data, size);
            return true;
        } else if (header.audioFormat == 2) {
            if (header.channels == 2) {
                uint32_t pairs = size / 2;
                pcmOut.resize(pairs * 4);
                uint32_t n = 0;
                for (uint32_t i = 0; i < pairs; i++) {
                    uint8_t byteL = data[i * 2];
                    uint8_t byteR = data[i * 2 + 1];
                    int16_t sL0 = 0, sL1 = 0, sR0 = 0, sR1 = 0;
                    decodeNibble(byteL & 0x0F, sL0, adpcmState);
                    decodeNibble((byteL >> 4) & 0x0F, sL1, adpcmState);
                    decodeNibble(byteR & 0x0F, sR0, adpcmStateR);
                    decodeNibble((byteR >> 4) & 0x0F, sR1, adpcmStateR);
                    pcmOut[n++] = sL0;
                    pcmOut[n++] = sR0;
                    pcmOut[n++] = sL1;
                    pcmOut[n++] = sR1;
                }
            } else {
                pcmOut.resize(size * 2);
                uint32_t n = 0;
                for (uint32_t i = 0; i < size; i++) {
                    uint8_t byte = data[i];
                    int16_t s0 = 0, s1 = 0;
                    decodeNibble(byte & 0x0F, s0, adpcmState);
                    decodeNibble((byte >> 4) & 0x0F, s1, adpcmState);
                    pcmOut[n++] = s0;
                    pcmOut[n++] = s1;
                }
            }
            return true;
        }
        return false;
    }

private:
    static inline void decodeNibble(uint8_t nibble, int16_t& sample, AdpcmState& state) {
        static const int indexTable[8] = { -1, -1, -1, -1, 2, 4, 6, 8 };
        static const int stepTable[89] = {
            7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45,
            50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230,
            253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963,
            1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327,
            3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487,
            12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767
        };

        int32_t step = stepTable[state.stepIndex];

        int32_t diff = step >> 3;
        if (nibble & 4) diff += step;
        if (nibble & 2) diff += (step >> 1);
        if (nibble & 1) diff += (step >> 2);

        if (nibble & 8) state.predictor -= diff;
        else state.predictor += diff;

        state.predictor = std::max((int32_t)-32768, std::min((int32_t)32767, state.predictor));

        state.stepIndex += indexTable[nibble & 7];
        state.stepIndex = std::max((int32_t)0, std::min((int32_t)88, state.stepIndex));

        sample = (int16_t)state.predictor;
    }
};
