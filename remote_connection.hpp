#pragma once

#include <libssh/sftp.h>
#include <string_view>
#include <expected>
#include <filesystem>
#include <vector>

struct RemoteConnection
{
public:
    int createRemoteConnection(const std::string_view host, const int port, const std::string_view username, const std::filesystem::path privateKey);

    std::expected<std::vector<std::filesystem::path>, std::string> static readDirectory(const RemoteConnection& con, const std::filesystem::path path);
    int static copyFile(const RemoteConnection& con, const std::filesystem::path& remoteSrc, const std::filesystem::path& localDst);

    ~RemoteConnection();
private:
    ssh_session m_ssh_session;
    ssh_key m_ssh_key;
    sftp_session m_sftp_session;
};