#include "gk2a_vid_gen.hpp"

#include <filesystem>
#include <spdlog/spdlog.h>
#include <fstream>

//constexpr std::string_view FFMPEG_PNG_TO_VID = "ffmpeg -f concat -safe 0 -i \"{}\" -framerate 60 -c:v libx264 -pix_fmt bgr24 -crf 18 \"{}\"";
constexpr std::string_view FFMPEG_PNG_TO_VID = "ffmpeg -f concat -safe 0 -i \"{}\" -framerate {} -c:v {} -pix_fmt {} -crf 18 \"{}\"";
constexpr std::string_view FFMPEG_CONCAT = "ffmpeg -f concat -safe 0 -i \"{}\" -c copy \"{}\"";

GK2AVidGen::GK2AVidGen(const std::string name, const std::string framerate, const std::string pixelFormat, const std::string pngDuration, const std::string encoder, const std::filesystem::path outputFilename, const std::filesystem::path outputFolder)
{
    if (! std::filesystem::exists(outputFolder))
        std::filesystem::create_directory(outputFolder);

    // new_images -> new_image_vid + (image_vid) -> concatted_vid -> image_vid
    m_newImageVidFile = outputFolder / fmt::format("{}/new_image_vid{}", std::filesystem::absolute(outputFolder).string(), outputFilename.extension().string());
    m_concattedVidFile = outputFolder / fmt::format("{}/concatted_vid{}", std::filesystem::absolute(outputFolder).string(), outputFilename.extension().string());

    m_pngDuration = pngDuration;
    m_outputFile = std::filesystem::absolute(outputFolder / outputFilename);

    const auto concatTxtFilePath = std::filesystem::absolute(outputFolder) / "vid_concat.txt";
        
    {
        std::ofstream concatTxt(concatTxtFilePath);
        concatTxt << "file \'" << std::filesystem::absolute(m_outputFile).string() << "\'\n";
        concatTxt << "file \'" << std::filesystem::absolute( m_newImageVidFile).string() << "\'";
    }

    m_oldPngsFile = std::filesystem::absolute(outputFolder / "old_pngs.txt");
    m_newPngsFile = std::filesystem::absolute(outputFolder / "new_pngs.txt");

    m_pngToVid = fmt::format(FFMPEG_PNG_TO_VID, std::filesystem::absolute(m_newPngsFile).string(), framerate, encoder, pixelFormat, std::filesystem::absolute(m_newImageVidFile).string());
    m_concatVids = fmt::format(FFMPEG_CONCAT, std::filesystem::absolute(concatTxtFilePath).string(), std::filesystem::absolute(m_concattedVidFile).string());
}

void GK2AVidGen::updateVid(const std::span<std::filesystem::path> storedImages)
{
    // Read record of images already in video
    std::vector<std::filesystem::path> oldImages;

    {
        std::ifstream oldImagesFile(m_oldPngsFile);
        std::string path;

        while (std::getline(oldImagesFile, path))
        {
            oldImages.emplace_back(std::move(path));
        }
    }

    // Determine new images
    std::vector<std::filesystem::path> newFiles{};

    for (const auto& file : storedImages)
    {
        if (file.extension() == ".png" && std::find(oldImages.begin(), oldImages.end(), file) == oldImages.end())
            newFiles.emplace_back(file);
    }

    spdlog::info("Old image count: {}\tNew image count: {}", oldImages.size(), storedImages.size());

    if (newFiles.size() > 0)
    {
        std::sort(newFiles.begin(), newFiles.end());

        {
            std::ofstream newImagesFile(m_newPngsFile);

            for (const auto& file : newFiles)
            {
                newImagesFile << "file " << file.string() << "\n";
                newImagesFile << std::format("duration {}", m_pngDuration) << "\n"; 
            }
        }

        int res = system(m_pngToVid.c_str());

        if (res != 0)
        {
            spdlog::error("PNG to Vid returned: {}", res);
            return;
        }

        if (std::filesystem::exists(m_outputFile))
        {
            res = system(m_concatVids.c_str());

            if (res != 0)
            {
                spdlog::error("Concat Vids failed, returned: {}", res);
                return;
            }

            std::filesystem::remove(m_outputFile);
            std::filesystem::rename(m_concattedVidFile, m_outputFile);
        }
        else
        {
            std::filesystem::rename(m_newImageVidFile, m_outputFile);
        }

        {
            std::ofstream newOldFiles(m_oldPngsFile, std::ios::app);

            for(const auto& file : newFiles)
                newOldFiles << std::filesystem::absolute(file).string() << "\n";
        }
    }

    if (std::filesystem::exists(m_newImageVidFile))
        std::filesystem::remove(m_newImageVidFile);

    if (std::filesystem::exists(m_newPngsFile))
        std::filesystem::remove(m_newPngsFile);
}