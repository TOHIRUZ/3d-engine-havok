#include "renderer/Image.h"

#include <fstream>
#include <stdexcept>
#include <vector>

namespace engine {

void writeBmp(const std::filesystem::path& path, std::uint32_t width, std::uint32_t height,
              std::span<const std::uint8_t> pixels, bool pixelsAreBgra) {
    constexpr std::uint32_t kHeaderSize = 54;
    const std::uint32_t rowSize = (width * 3 + 3) & ~3u;
    std::vector<std::uint8_t> file(kHeaderSize + static_cast<std::size_t>(rowSize) * height);
    const auto put = [&file](std::size_t offset, std::uint32_t value, int bytes) {
        for (int i = 0; i < bytes; ++i) {
            file[offset + i] = static_cast<std::uint8_t>(value >> (8 * i));
        }
    };
    file[0] = 'B';
    file[1] = 'M';
    put(2, static_cast<std::uint32_t>(file.size()), 4);
    put(10, kHeaderSize, 4);
    put(14, 40, 4);
    put(18, width, 4);
    put(22, height, 4);
    put(26, 1, 2);
    put(28, 24, 2);
    put(34, rowSize * height, 4);

    const int blue = pixelsAreBgra ? 0 : 2;
    for (std::uint32_t y = 0; y < height; ++y) {
        const std::uint8_t* source = pixels.data() + static_cast<std::size_t>(y) * width * 4;
        std::uint8_t* target = file.data() + kHeaderSize + static_cast<std::size_t>(height - 1 - y) * rowSize;
        for (std::uint32_t x = 0; x < width; ++x, source += 4, target += 3) {
            target[0] = source[blue];
            target[1] = source[1];
            target[2] = source[2 - blue];
        }
    }

    std::ofstream stream(path, std::ios::binary);
    stream.write(reinterpret_cast<const char*>(file.data()), static_cast<std::streamsize>(file.size()));
    if (!stream) {
        throw std::runtime_error("Could not write " + path.string());
    }
}

} // namespace engine
