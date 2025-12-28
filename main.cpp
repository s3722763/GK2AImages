#include "remote_connection.hpp"
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <spdlog/spdlog.h>
#include <thread>

constexpr std::string_view FFMPEG_PNG_TO_H264 = "ffmpeg -f concat -safe 0 -i \"{}\" -framerate 60 -c:v libx264 -pix_fmt bgr24 -crf 18 \"{}\"";
//constexpr std::string_view FFMPEG_PNG_TO_AV1 = "ffmpeg -framerate 60 -i new_images.txt -c:v libx264 -pix_fmt rgb24 -crf 18 temp_images.mp4";
constexpr std::string_view FFMPEG_CONCAT = "ffmpeg -f concat -safe 0 -i \"{}\" -c copy \"{}\"";

void updateLocalFiles(const RemoteConnection& rc, const std::filesystem::path& image_scratchpad, const std::filesystem::path& satdump_rootpath)
{
    if (! std::filesystem::exists(image_scratchpad))
        std::filesystem::create_directory(image_scratchpad);

    auto satdump_runs_res = RemoteConnection::readDirectory(rc, satdump_rootpath);

    for (const auto& run : satdump_runs_res.value_or(std::vector<std::filesystem::path>{}))
    {
        spdlog::info("Looking at run: {}", run.c_str());

        const auto run_root = image_scratchpad / run.filename();
        const auto ir_map_folder = run_root / "IR_MAP";
        const auto ir_folder = run_root / "IR";
        const auto ir105_folder = run_root / "IR105";
        const auto product_folder = run_root / "product";

        if (! std::filesystem::exists(run_root))
            std::filesystem::create_directory(run_root);

        if (! std::filesystem::exists(ir_map_folder))
            std::filesystem::create_directory(ir_map_folder);

        if (! std::filesystem::exists(ir_folder))
            std::filesystem::create_directory(ir_folder);

        if (! std::filesystem::exists(ir105_folder))
            std::filesystem::create_directory(ir105_folder);

        if (! std::filesystem::exists(product_folder))
            std::filesystem::create_directory(product_folder);

        auto captures_res = RemoteConnection::readDirectory(rc, run / "IMAGES/GK-2A");

        for (const auto& capture : captures_res.value_or(std::vector<std::filesystem::path>{}))
        {
            const auto capture_name = capture.filename().string();
            
            const auto files = RemoteConnection::readDirectory(rc, capture);

            for (const auto file : files.value_or(std::vector<std::filesystem::path>{}))
            {
                const auto filename = file.filename().string();
                spdlog::info("Found file: {}", filename.c_str());

                if (filename == "ami_rgb_Clean_Longwave_IR_Window_Band_map.png")
                {
                    const auto localFile = ir_map_folder / fmt::format("{}.png", capture_name);
                    
                    if (! std::filesystem::exists(localFile))
                        RemoteConnection::copyFile(rc, file, ir_map_folder / fmt::format("{}.png", capture_name));
                }
                else if (filename == "ami_rgb_Clean_Longwave_IR_Window_Band.png")
                {
                    const auto localFile = ir_folder / fmt::format("{}.png", capture_name);
                    
                    if (! std::filesystem::exists(localFile))
                        RemoteConnection::copyFile(rc, file, localFile);
                }
                else if (filename.starts_with("GK2A_IR105"))
                {
                    const auto localFile = ir105_folder / fmt::format("{}.png", capture_name);
                    
                    if (! std::filesystem::exists(localFile))
                        RemoteConnection::copyFile(rc, file, localFile);
                }
                else if (filename == "product.cbor")
                {
                    const auto localFile = product_folder / fmt::format("{}.cbor", capture_name);
                    
                    if (! std::filesystem::exists(localFile))
                        RemoteConnection::copyFile(rc, file, localFile);
                }
            }
        }
    }
}

void updateImageVideo(const std::filesystem::path& folder, const std::span<std::filesystem::path> oldFiles, const std::span<std::filesystem::path> currentFiles, bool ignore_old_video)
{
    const auto srcTextFile = folder / "new_files.txt";
    const auto tempVideoFileH264 = folder / "new_images.mp4";
    const auto tempVideoFileH264Concat = folder / "new_images_concat.mp4";
    const auto videoFileH264 = folder / "images.mp4";

    std::vector<std::filesystem::path> newFiles{};

    for (const auto& file : currentFiles)
    {
        //spdlog::info("File: {}", file.filename().string());

        if (file.extension() == ".png" && file.filename() != "images.mp4" &&
            std::find(oldFiles.begin(), oldFiles.end(), file) == oldFiles.end())
            newFiles.emplace_back(file);
    }

    std::sort(newFiles.begin(), newFiles.end());

    {
        std::ofstream newImagesFile(folder / "new_files.txt");

        for (const auto& file : newFiles)
        {
            newImagesFile << "file " << file.filename().string() << "\n";
            newImagesFile << "duration 0.01666" << "\n"; // 60FPS
        }
    }

    const auto ffmpegPngToH264 = fmt::format(FFMPEG_PNG_TO_H264, srcTextFile.c_str(), tempVideoFileH264.c_str()); 

    spdlog::info("Running ffmpeg command: {}", ffmpegPngToH264);

    int res = system(ffmpegPngToH264.c_str());

    if (res != 0)
        spdlog::error("Command returned: {}", res);
    else
    {
        if (! std::filesystem::exists(videoFileH264) || ignore_old_video)
        {
            std::filesystem::rename(tempVideoFileH264, videoFileH264);
        }
        else
        {
            const auto autoConcatTxtFilePath = folder / "images_concat.txt";

            // Concat new onto old
            {
                std::ofstream concatTxt(autoConcatTxtFilePath);
                concatTxt << "file " << videoFileH264.filename().string() << "\n"; 
                concatTxt << "file " << tempVideoFileH264.filename().string() << "\n"; 
            }

            const auto ffmpegConcat = fmt::format(FFMPEG_CONCAT, autoConcatTxtFilePath.string(), tempVideoFileH264Concat.string());
            
            res = system(ffmpegConcat.c_str());

            std::filesystem::remove(videoFileH264); 
            std::filesystem::rename(tempVideoFileH264Concat, videoFileH264);
        }

        std::filesystem::remove(tempVideoFileH264); 
    }
}

void checkForChanges(const std::filesystem::path& image_scratchpad, bool ignore_old_video)
{
    if (ignore_old_video)
        spdlog::info("Ignoring old video therefore generating new one");

    for (const auto& folder : std::filesystem::directory_iterator(image_scratchpad))
    {
        spdlog::info("Checking for changes in {}", folder.path().c_str());

        if (folder.path().filename().string().starts_with("."))
            continue; // Skip hidden/parent directories

        const std::array<std::filesystem::path, 3> products = {folder.path() / "IR", folder.path() / "IR_MAP", folder.path() / "IR105"};

        for (const auto& product : products)
        {
            const auto old_files = product / "old_files.txt";
            std::vector<std::filesystem::path> old_images{};

            if (std::filesystem::exists(old_files) && ! ignore_old_video)
            {
                std::ifstream old_files_file(old_files);
                std::string line;

                while (std::getline(old_files_file, line))
                    old_images.emplace_back(line);
            }

            std::vector<std::filesystem::path> images{};

            for (const auto& file : std::filesystem::directory_iterator(product))
            {
                 if (file.path().filename().string().starts_with(".") || file.path().extension() == ".txt")
                    continue;

                images.emplace_back(file.path());
            }

            spdlog::info("Old image count: {}\tNew image count: {}", old_images.size(), images.size());

            if (old_images.size() != images.size())
            {
                spdlog::info("New images detected");
                
                // Generate new images
                updateImageVideo(product, old_images, images, ignore_old_video);

                std::ofstream old_files_file(old_files);
                
                for (const auto& image : images)
                {
                    old_files_file << image.filename().string() << "\n";
                }
            }
        }
    }
}

int main(int argc, char** argv)
{
    std::string host = "192.168.0.102";
    int port = 22;
    std::string username = "danielmi";
    std::filesystem::path private_key = "/home/daniel/.ssh/id_ed25519";
    std::filesystem::path satdump_rootpath = "/home/danielmi/live_output";
    std::filesystem::path image_scratchpad = "./images";

    auto rc = RemoteConnection();
    rc.createRemoteConnection("192.168.0.102", 22, "danielmi", private_key);

    while(1)
    {
        updateLocalFiles(rc, image_scratchpad, satdump_rootpath);
        checkForChanges(image_scratchpad, false);

        spdlog::info("Sleeping for 2 minutes");
        std::this_thread::sleep_for(std::chrono::minutes(2));
    }

    return 0;
}