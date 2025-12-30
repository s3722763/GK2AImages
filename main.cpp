#include "remote_connection.hpp"
#include "gk2a_vid_gen.hpp"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <spdlog/spdlog.h>
#include <thread>


void updateLocalFiles(const RemoteConnection& rc, const std::filesystem::path& image_scratchpad, const std::filesystem::path& capture_root)
{
    if (! std::filesystem::exists(image_scratchpad))
        std::filesystem::create_directory(image_scratchpad);

    spdlog::info("Looking at catpure folder: {}", capture_root.c_str());

    const auto run_root = image_scratchpad / capture_root.filename();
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

    auto captures_res = RemoteConnection::readDirectory(rc, capture_root / "IMAGES/GK-2A");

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

std::unordered_map<std::filesystem::path, std::vector<std::filesystem::path>> createNewImagesTxt(const std::filesystem::path& root_folder)
{
    std::unordered_map<std::filesystem::path, std::vector<std::filesystem::path>> result{};

    for (const auto& folder : std::filesystem::directory_iterator(root_folder))
    {
        spdlog::info("Checking files in {}", folder.path().c_str());

        if (folder.path().filename().string().starts_with("."))
            continue; // Skip hidden/parent directories

        const std::array<std::filesystem::path, 3> products = {folder.path() / "IR", folder.path() / "IR_MAP", folder.path() / "IR105"};

        for (const auto& product : products)
        {
            std::vector<std::filesystem::path> images{};

            for (const auto& file : std::filesystem::directory_iterator(product))
            {
                 if (file.path().filename().string().starts_with(".") || file.path().extension() == ".txt")
                    continue;

                images.emplace_back(std::filesystem::absolute(file));
            }

            result[product] = std::move(images);
        }
    }

    return result;
}

void createGK2AVidGeneratorsForFolder(std::unordered_map<std::filesystem::path, std::vector<GK2AVidGen>>& gk2aVidGenerators, const std::filesystem::path& folder)
{
    GK2AVidGen h264_60fps_vid_gen("H264_60", "60", "bgr24", "0.01666", "libx264", "H264_60.mp4", folder / "H264_60");
    GK2AVidGen h264_30fps_vid_gen("H264_30", "30", "bgr24", "0.03333", "libx264", "H264_30.mp4", folder / "H264_30");

    std::vector<GK2AVidGen> vidGenerators = {std::move(h264_60fps_vid_gen), std::move(h264_30fps_vid_gen)};

    gk2aVidGenerators[folder] = vidGenerators;
}

int main(int argc, char** argv)
{
    std::string host = "192.168.0.102";
    int port = 22;
    std::string username = "danielmi";
    std::filesystem::path private_key = "/home/daniel/.ssh/id_ed25519";
    std::filesystem::path satdump_rootpath = "/home/danielmi/gk2a_lrit_cap";
    std::filesystem::path image_scratchpad = "./images";

    //

    auto rc = RemoteConnection();
    rc.createRemoteConnection("192.168.0.102", 22, "danielmi", private_key);

    std::unordered_map<std::filesystem::path, std::vector<GK2AVidGen>> gk2aVidGenerators;

    while(1)
    {
        updateLocalFiles(rc, image_scratchpad, satdump_rootpath);
        auto newImages = createNewImagesTxt(image_scratchpad);

        for (auto& [product, images] : newImages)
        {
            if (! gk2aVidGenerators.contains(product))
                createGK2AVidGeneratorsForFolder(gk2aVidGenerators, product);

            for (auto& vidGen : gk2aVidGenerators[product])
                vidGen.updateVid(images);
        }

        spdlog::info("Sleeping for 2 minutes");
        std::this_thread::sleep_for(std::chrono::minutes(2));
    }

    return 0;
}