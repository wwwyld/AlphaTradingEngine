#include <array>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>

#include <openssl/evp.h>

namespace {

std::string to_hex(const unsigned char* data, std::size_t size) {
    std::ostringstream out;
    out << std::hex << std::setfill('0');
    for (std::size_t i = 0; i < size; ++i) {
        out << std::setw(2) << static_cast<unsigned int>(data[i]);
    }
    return out.str();
}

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
    return to_hex(digest.data(), digest_len);
}

// BIP39 mnemonic-to-seed primitive. This function is exercised only with the
// published, non-secret BIP39 test vector below; no candidate search is present.
std::string bip39_test_seed_hex(const std::string& mnemonic,
                                const std::string& passphrase) {
    const std::string salt = "mnemonic" + passphrase;
    std::array<unsigned char, 64> seed{};

    const int ok = PKCS5_PBKDF2_HMAC(
        mnemonic.data(), static_cast<int>(mnemonic.size()),
        reinterpret_cast<const unsigned char*>(salt.data()),
        static_cast<int>(salt.size()), 2048, EVP_sha512(),
        static_cast<int>(seed.size()), seed.data());

    if (ok != 1) {
        throw std::runtime_error("OpenSSL PBKDF2-HMAC-SHA512 failed");
    }
    return to_hex(seed.data(), seed.size());
}

bool self_test() {
    constexpr char sha_expected[] =
        "e3b0c44298fc1c149afbf4c8996fb924"
        "27ae41e4649b934ca495991b7852b855";
    if (sha256_hex("") != sha_expected) {
        std::cerr << "SHA-256 self-test FAILED\n";
        return false;
    }
    std::cout << "SHA-256 self-test PASSED\n";

    // Official BIP39 test vector: "abandon" x11 + "about", passphrase "TREZOR".
    constexpr char mnemonic[] =
        "abandon abandon abandon abandon abandon abandon "
        "abandon abandon abandon abandon abandon about";
    constexpr char seed_expected[] =
        "c55257c360c07c72029aebc1b53c05ed"
        "0362ada38ead3e3e9efa3708e5349553"
        "1f09a6987599d18264c1e1c92f2cf141"
        "630c7a3c4ab7c81b2f001698e7463b04";

    if (bip39_test_seed_hex(mnemonic, "TREZOR") != seed_expected) {
        std::cerr << "BIP39 PBKDF2 test FAILED\n";
        return false;
    }
    std::cout << "BIP39 PBKDF2-HMAC-SHA512 test PASSED\n";
    std::cout << "No wallet input, network access, or candidate enumeration is used.\n";
    return true;
}

} // namespace

int main(int argc, char** argv) {
    try {
        if (argc == 2 && std::string(argv[1]) == "--self-test") {
            return self_test() ? 0 : 1;
        }
        std::cout << "CryptoRecoveryLab 0.2.0\n"
                  << "Usage: crypto_recovery_lab --self-test\n"
                  << "Runs public SHA-256 and BIP39 derivation test vectors.\n";
        return 0;
    } catch (const std::exception& ex) {
        std::cerr << "Fatal: " << ex.what() << '\n';
        return 2;
    }
}
