#include <array>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

#include <algorithm>
#include <openssl/evp.h>
#include <openssl/hmac.h>

#ifndef BIP39_WORDLIST_PATH
#error "BIP39_WORDLIST_PATH must point to the bundled English wordlist"
#endif

namespace {

using WordIndex = std::unordered_map<std::string, std::uint16_t>;

std::string to_hex(const unsigned char* data, std::size_t size) {
    std::ostringstream out;
    out << std::hex << std::setfill('0');
    for (std::size_t i = 0; i < size; ++i) {
        out << std::setw(2) << static_cast<unsigned int>(data[i]);
    }
    return out.str();
}

std::array<unsigned char, 32> sha256_bytes(const unsigned char* data,
                                           std::size_t size) {
    std::array<unsigned char, 32> digest{};
    unsigned int digest_len = 0;
    EVP_MD_CTX* ctx = EVP_MD_CTX_new();
    if (ctx == nullptr) {
        throw std::runtime_error("EVP_MD_CTX_new failed");
    }

    const bool ok =
        EVP_DigestInit_ex(ctx, EVP_sha256(), nullptr) == 1 &&
        EVP_DigestUpdate(ctx, data, size) == 1 &&
        EVP_DigestFinal_ex(ctx, digest.data(), &digest_len) == 1;
    EVP_MD_CTX_free(ctx);

    if (!ok || digest_len != static_cast<unsigned int>(digest.size())) {
        throw std::runtime_error("OpenSSL SHA-256 operation failed");
    }
    return digest;
}

std::string sha256_hex(const std::string& input) {
    const auto digest = sha256_bytes(
        reinterpret_cast<const unsigned char*>(input.data()), input.size());
    return to_hex(digest.data(), digest.size());
}

WordIndex load_english_wordlist() {
    std::ifstream input(BIP39_WORDLIST_PATH);
    if (!input) {
        throw std::runtime_error(
            std::string("Cannot open BIP39 wordlist: ") + BIP39_WORDLIST_PATH);
    }

    WordIndex index;
    std::string word;
    std::uint16_t position = 0;
    while (std::getline(input, word)) {
        if (word.empty() || index.find(word) != index.end()) {
            throw std::runtime_error("BIP39 wordlist contains an empty or duplicate entry");
        }
        index.emplace(word, position++);
    }
    if (position != 2048) {
        throw std::runtime_error("BIP39 English wordlist must contain exactly 2048 words");
    }
    return index;
}

// Validates a standard 12-word BIP39 mnemonic's word membership and checksum.
// It does not generate candidates, access wallets, or perform network activity.
bool validate_bip39_12(const std::string& mnemonic, const WordIndex& word_index) {
    std::istringstream input(mnemonic);
    std::array<std::uint16_t, 12> indices{};
    std::string word;

    for (std::size_t i = 0; i < indices.size(); ++i) {
        if (!(input >> word)) {
            return false;
        }
        const auto found = word_index.find(word);
        if (found == word_index.end()) {
            return false;
        }
        indices[i] = found->second;
    }
    if (input >> word) {
        return false;
    }

    // 12 words encode 128 entropy bits followed by a 4-bit SHA-256 checksum.
    std::array<unsigned char, 16> entropy{};
    unsigned int supplied_checksum = 0;
    for (std::size_t word_number = 0; word_number < indices.size(); ++word_number) {
        for (unsigned int bit = 0; bit < 11; ++bit) {
            const unsigned int value = (indices[word_number] >> (10U - bit)) & 1U;
            const std::size_t bit_position = word_number * 11U + bit;
            if (bit_position < 128U) {
                if (value != 0U) {
                    entropy[bit_position / 8U] |=
                        static_cast<unsigned char>(1U << (7U - (bit_position % 8U)));
                }
            } else {
                supplied_checksum = (supplied_checksum << 1U) | value;
            }
        }
    }

    const auto hash = sha256_bytes(entropy.data(), entropy.size());
    const unsigned int expected_checksum = hash[0] >> 4U;
    return supplied_checksum == expected_checksum;
}

using Bytes64 = std::array<unsigned char, 64>;

Bytes64 hmac_sha512(const unsigned char* key, std::size_t key_size,
                    const unsigned char* data, std::size_t data_size) {
    Bytes64 output{};
    unsigned int output_size = 0;
    if (HMAC(EVP_sha512(), key, static_cast<int>(key_size), data, data_size,
             output.data(), &output_size) == nullptr ||
        output_size != output.size()) {
        throw std::runtime_error("HMAC-SHA512 failed");
    }
    return output;
}

std::vector<unsigned char> from_hex(const std::string& hex) {
    if (hex.size() % 2 != 0) throw std::runtime_error("Odd-length hex input");
    std::vector<unsigned char> bytes;
    bytes.reserve(hex.size() / 2);
    for (std::size_t i = 0; i < hex.size(); i += 2) {
        bytes.push_back(static_cast<unsigned char>(
            std::stoul(hex.substr(i, 2), nullptr, 16)));
    }
    return bytes;
}

struct Bip32ExtendedPrivateKey {
    std::array<unsigned char, 32> private_key{};
    std::array<unsigned char, 32> chain_code{};
};

Bip32ExtendedPrivateKey bip32_master_key(const std::vector<unsigned char>& seed) {
    static constexpr unsigned char key[] = "Bitcoin seed";
    const Bytes64 digest = hmac_sha512(key, sizeof(key) - 1, seed.data(), seed.size());
    Bip32ExtendedPrivateKey result;
    std::copy_n(digest.begin(), 32, result.private_key.begin());
    std::copy_n(digest.begin() + 32, 32, result.chain_code.begin());
    return result;
}

// BIP39 mnemonic-to-seed primitive, exercised only with a published test vector.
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

    const WordIndex word_index = load_english_wordlist();
    if (word_index.size() != 2048 || word_index.at("abandon") != 0 ||
        word_index.at("zoo") != 2047) {
        std::cerr << "BIP39 wordlist integrity test FAILED\n";
        return false;
    }
    std::cout << "BIP39 English wordlist integrity test PASSED (2048 words)\n";

    constexpr char mnemonic[] =
        "abandon abandon abandon abandon abandon abandon "
        "abandon abandon abandon abandon abandon about";
    if (!validate_bip39_12(mnemonic, word_index)) {
        std::cerr << "BIP39 valid mnemonic checksum test FAILED\n";
        return false;
    }
    std::cout << "BIP39 12-word checksum test PASSED\n";

    constexpr char bad_checksum[] =
        "abandon abandon abandon abandon abandon abandon "
        "abandon abandon abandon abandon abandon abandon";
    if (validate_bip39_12(bad_checksum, word_index)) {
        std::cerr << "BIP39 invalid checksum rejection test FAILED\n";
        return false;
    }

    constexpr char unknown_word[] =
        "abandon abandon abandon abandon abandon abandon "
        "abandon abandon abandon abandon abandon notaword";
    if (validate_bip39_12(unknown_word, word_index)) {
        std::cerr << "BIP39 unknown word rejection test FAILED\n";
        return false;
    }

    constexpr char wrong_count[] = "abandon abandon about";
    if (validate_bip39_12(wrong_count, word_index)) {
        std::cerr << "BIP39 wrong word-count rejection test FAILED\n";
        return false;
    }
    std::cout << "BIP39 invalid checksum / unknown word / wrong count rejection tests PASSED\n";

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

    // Official BIP32 test vector 1: master node derived from seed 000102...0f.
    const auto bip32_seed = from_hex("000102030405060708090a0b0c0d0e0f");
    const auto master = bip32_master_key(bip32_seed);
    constexpr char expected_master_private[] =
        "e8f32e723decf4051aefac8e2c93c9c5b214313817cdb01a1494b917c8436b35";
    constexpr char expected_master_chain[] =
        "873dff81c02f525623fd1fe5167eac3a55a049de3d314bb42ee227ffed37d508";
    if (to_hex(master.private_key.data(), master.private_key.size()) != expected_master_private ||
        to_hex(master.chain_code.data(), master.chain_code.size()) != expected_master_chain) {
        std::cerr << "BIP32 master-key test FAILED\\n";
        return false;
    }
    std::cout << "BIP32 master private key and chain code test PASSED\\n";
    std::cout << "Tests use public vectors only; no wallet input or candidate search.\n";
    return true;
}

} // namespace

int main(int argc, char** argv) {
    try {
        if (argc == 2 && std::string(argv[1]) == "--self-test") {
            return self_test() ? 0 : 1;
        }
        std::cout << "CryptoRecoveryLab 0.4.0\n"
                  << "Usage: crypto_recovery_lab --self-test\n"
                  << "Validates public BIP39 vectors and the bundled 12-word checksum implementation.\n";
        return 0;
    } catch (const std::exception& ex) {
        std::cerr << "Fatal: " << ex.what() << '\n';
        return 2;
    }
}
