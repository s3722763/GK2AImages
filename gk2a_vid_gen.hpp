#pragma once

#include <string_view>
#include <string>
#include <span>
#include <filesystem>

#include <fmt/format.h>

struct GK2AVidGen
{
    std::filesystem::path m_oldPngsFile;
    std::filesystem::path m_newPngsFile;
    std::filesystem::path m_outputFile;
    
    std::filesystem::path m_newImageVidFile;
    std::filesystem::path m_concattedVidFile;

    std::string m_pngToVid;
    std::string m_concatVids;

    std::string m_pngDuration;

    GK2AVidGen() = delete;
    GK2AVidGen(const std::string name, const std::string framerate, const std::string pixelFormat, const std::string pngDuration, const std::string encoder, const std::filesystem::path outputFilename, const std::filesystem::path outputFolder);

    void updateVid(const std::span<std::filesystem::path> storedImages);
};