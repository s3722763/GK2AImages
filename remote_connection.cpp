#include "libssh/libssh.h"
#include "libssh/sftp.h"
#include "remote_connection.hpp"

#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <ios>
#include <spdlog/spdlog.h>
#include <cstdio>
#include <iostream>

#include <expected>

constexpr size_t MAX_FILE_BUFFER_SIZE = 16384; 


int verify_knownhost(ssh_session session)
{
    enum ssh_known_hosts_e state;
    unsigned char *hash = NULL;
    ssh_key srv_pubkey = NULL;
    size_t hlen;
    char *hexa;
    int rc;
    std::string input;
 
    rc = ssh_get_server_publickey(session, &srv_pubkey);
    if (rc < 0) {
        return -1;
    }
 
    rc = ssh_get_publickey_hash(srv_pubkey,
                                SSH_PUBLICKEY_HASH_SHA256,
                                &hash,
                                &hlen);
    ssh_key_free(srv_pubkey);
    if (rc < 0) {
        return -1;
    }
 
    state = ssh_session_is_known_server(session);
    switch (state) {
        case SSH_KNOWN_HOSTS_OK:
            /* OK */
 
            break;
        case SSH_KNOWN_HOSTS_CHANGED:
            spdlog::error("Host key for server changed: it is now:\nPublic key hash ");
            ssh_print_hash(SSH_PUBLICKEY_HASH_SHA256, hash, hlen);
            spdlog::error("For security reasons, connection will be stopped");
            ssh_clean_pubkey_hash(&hash);
 
            return -1;
        case SSH_KNOWN_HOSTS_OTHER:
            spdlog::error("The host key for this server was not found but an other"
                    "type of key exists.");
            spdlog::error("An attacker might change the default server key to"
                    "confuse your client into thinking the key does not exist");
            ssh_clean_pubkey_hash(&hash);
 
            return -1;
        case SSH_KNOWN_HOSTS_NOT_FOUND:
            spdlog::error("Could not find known host file.");
            spdlog::error("If you accept the host key here, the file will be"
                    "automatically created.");
 
            /* FALL THROUGH to SSH_SERVER_NOT_KNOWN behavior */
 
        case SSH_KNOWN_HOSTS_UNKNOWN:
            hexa = ssh_get_hexa(hash, hlen);
            spdlog::error("The server is unknown. Do you trust the host key?\n");
            spdlog::error("Public key hash: {}\n", hexa);
            ssh_string_free_char(hexa);
            ssh_clean_pubkey_hash(&hash);

            std::cin >> input;
 
            if (input != "yes") {
                return -1;
            }
 
            rc = ssh_session_update_known_hosts(session);
            if (rc < 0) {
                spdlog::error("Error {}", strerror(errno));
                return -1;
            }
 
            break;
        case SSH_KNOWN_HOSTS_ERROR:
            spdlog::error("Error {}", ssh_get_error(session));
            ssh_clean_pubkey_hash(&hash);
            return -1;
    }
 
    ssh_clean_pubkey_hash(&hash);
    return 0;
}

int RemoteConnection::createRemoteConnection(const std::string_view host, const int port, const std::string_view username, const std::filesystem::path privateKey)
{
    int verbosity = SSH_LOG_PROTOCOL;

    m_ssh_session = ssh_new();

    if (m_ssh_session != nullptr)
    {
        ssh_options_set(m_ssh_session, SSH_OPTIONS_HOST, host.data());
        ssh_options_set(m_ssh_session, SSH_OPTIONS_LOG_VERBOSITY, &verbosity);
        ssh_options_set(m_ssh_session, SSH_OPTIONS_PORT, &port);
        ssh_options_set(m_ssh_session, SSH_OPTIONS_USER, username.data());

        // Connect
        int status = SSH_OK;
        status = ssh_connect(m_ssh_session);

        if (status != SSH_OK)
        {
            spdlog::error("Error connecting to {}:{} : {}", host, port, ssh_get_error(m_ssh_session));
            return status;
        }

        if (verify_knownhost(m_ssh_session) != 0)
            return -1;

        spdlog::info("Loading private key {}\tExists: {}", privateKey.c_str(), std::filesystem::exists(privateKey));
        status = ssh_pki_import_privkey_file(privateKey.c_str(), NULL, NULL, NULL, &m_ssh_key);
        
        if (status != SSH_OK)
        {
            spdlog::error("Error reading private key: {}", status);
            return status;
        }

        status = ssh_userauth_publickey(m_ssh_session, NULL, m_ssh_key);

        if (status != SSH_OK)
        {
            spdlog::error("Error authorizing with private key: {}", ssh_get_error(m_ssh_session));
            return status;
        }

        // Setup SFTP
        m_sftp_session = sftp_new(m_ssh_session);

        if (m_sftp_session == nullptr)
        {
            spdlog::error("Error creating SFTP session: {}", ssh_get_error(m_ssh_session));
            return -1;
        }

        status = sftp_init(m_sftp_session);

        if (status != SSH_OK)
        {
            spdlog::error("Error initialising sftp: {}", sftp_get_error(m_sftp_session));
            return status;
        }
    }

    return SSH_OK;
}

std::expected<std::vector<std::filesystem::path>, std::string> RemoteConnection::readDirectory(const RemoteConnection& con, const std::filesystem::path path)
{
    sftp_dir dir;
    sftp_attributes attr;
    std::vector<std::filesystem::path> folders;

    spdlog::info("Reading directory: {}", path.string());

    dir = sftp_opendir(con.m_sftp_session, path.c_str());

    if (! dir)
    {
        return std::unexpected(fmt::format("Error accessing directory {}: {}", path.c_str(), ssh_get_error(con.m_sftp_session)));
    }

    spdlog::info("Found filesystem items: ");
    while ((attr = sftp_readdir(con.m_sftp_session, dir)) != nullptr)
    {
        if (! std::string(attr->name).starts_with("."))
            folders.emplace_back(path / attr->name);

        sftp_attributes_free(attr);
    }

    if (! sftp_dir_eof(dir))
    {
        sftp_closedir(dir);
        return std::unexpected<std::string>(fmt::format("Cant list directory: {}", ssh_get_error(con.m_sftp_session)));
    }

    sftp_closedir(dir);

    return folders;
}

int RemoteConnection::copyFile(const RemoteConnection& con, const std::filesystem::path& remoteSrc, const std::filesystem::path& localDst)
{
    spdlog::info("Copying file {} to {}", remoteSrc.c_str(), localDst.c_str());

    int access_type = O_RDONLY;
    sftp_file remoteFile;

    std::ofstream dstFile;
    std::vector<uint8_t> buffer;
    
    buffer.resize(MAX_FILE_BUFFER_SIZE);

    remoteFile = sftp_open(con.m_sftp_session, remoteSrc.c_str(), O_RDONLY, 0);
    if (remoteFile == nullptr)
    {
        spdlog::error("Could not open remote file for reading: {}", ssh_get_error(con.m_ssh_session));
        return SSH_ERROR;
    }

    dstFile.open(localDst, std::ios_base::binary);

    if (! dstFile.is_open())
    {
        spdlog::error("Failed to open file for writing: {}", localDst.c_str());
        sftp_close(remoteFile);
        return SSH_ERROR;
    }

    for (;;)
    {
        int bytes_read = sftp_read(remoteFile, buffer.data(), buffer.size());

        if (bytes_read == 0)
            break;
        else if (bytes_read < 0)
        {
            spdlog::error("Failed reading file {}: {}", remoteSrc.c_str(), ssh_get_error(con.m_ssh_session));
            sftp_close(remoteFile);
            return SSH_ERROR;
        }

        dstFile.write(reinterpret_cast<const char*>(buffer.data()), bytes_read);
    }

    int status = sftp_close(remoteFile);

    if (status != SSH_OK)
    {
        spdlog::error("Could not close remote file {}: {}", remoteSrc.c_str(), ssh_get_error(con.m_ssh_session));

        return status;
    }

    return SSH_OK;
}

RemoteConnection::~RemoteConnection()
{
    if (m_sftp_session)
        sftp_free(m_sftp_session);

    if (m_ssh_key)
        ssh_key_free(m_ssh_key);

    if (ssh_is_connected(m_ssh_session))
        ssh_disconnect(m_ssh_session);
    
    if (m_ssh_session)
        ssh_free(m_ssh_session);
}