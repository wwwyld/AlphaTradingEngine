#include <array>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>

#include <openssl/evp.h>

namespace {

std::string sha256_hex(const std::string& input) {
    std::array<unsigned char, EVP_MAX_MD_SIZE> digest{};
    unsigned int digest_len = 0;

    EVP_MD_CTX* ctx = EVP_MD_CTX_new();
    if (ctx == nullptr) {
        throw std::runtime_error("EVP_MD_CTX_new failed");
    }

    const bool ok =
        EVP_DigestInit_ex(ctx, EVP_sha256(), nullptr) == 1 &&
        EVP_DigestUpdate(ctx, input.data(), input.size()) == 1 &&
        EVP_DigestFinal_ex(ctx, digest.data(), &digest_len) == 1;

    EVP_MD_CTX_free(ctx);
    if (!ok) {
        throw std::runtime_error("OpenSSL SHA-256 operation failed");
    }

    std::ostringstream out;
    out << std::hex << std::setfill('0');
    for (unsigned int i = 0; i < digest_len; ++i) {
        out << std::setw(2) << static_cast<unsigned int>(digest[i]);
    }
    return out.str();
}

bool self_test() {
    // Public, non-secret SHA-256 known-answer test vector.
    constexpr char expected[] =
        "e3b0c44298fc1c149afbf4c8996fb924"
        "27ae41e4649b934ca495991b7852b855";
    const auto actual = sha256_hex("");
    if (actual != expected) {
        std::cerr << "SHA-256 self-test FAILED\n";
        return false;
    }
    std::cout << "SHA-256 self-test PASSED\n";
    std::cout << "OpenSSL primitive is ready for local test-vector work.\n";
    return true;
}

} // namespace

int main(int argc, char** argv) {
    try {
        if (argc == 2 && std::string(argv[1]) == "--self-test") {
            return self_test() ? 0 : 1;
        }
        std::cout << "CryptoRecoveryLab 0.1.0\n"
                  << "Usage: crypto_recovery_lab --self-test\n"
                  << "Authorized local test-wallet research only.\n";
        return 0;
    } catch (const std::exception& ex) {
        std::cerr << "Fatal: " << ex.what() << '\n';
        return 2;
    }
}
