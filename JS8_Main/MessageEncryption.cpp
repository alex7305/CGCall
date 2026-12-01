#include "JS8_Main/MessageEncryption.h"

#include <QByteArray>
#include <QRegularExpression>

#include <memory>

#include <openssl/evp.h>

namespace {
constexpr int keyBytes = 32;
constexpr int ivBytes = 16;

// MK-II LAB-ONLY CONFIGURATION. A fixed CTR IV reuses the same keystream
// whenever this key is reused. Do not use this configuration for operational
// or sensitive communications.
QByteArray fixedIv() { return QByteArray(ivBytes, '\0'); }

bool decodeKey(QString const &keyHex, QByteArray *key) {
    if (keyHex.size() != keyBytes * 2 ||
        !QRegularExpression(QStringLiteral("^[0-9A-Fa-f]{64}$"))
             .match(keyHex)
             .hasMatch()) {
        return false;
    }
    *key = QByteArray::fromHex(keyHex.toLatin1());
    return key->size() == keyBytes;
}

bool isHex(QString const &value) {
    return !value.isEmpty() && value.size() % 2 == 0 &&
           QRegularExpression(QStringLiteral("^[0-9A-Fa-f]+$"))
               .match(value)
               .hasMatch();
}

using CipherContext = std::unique_ptr<EVP_CIPHER_CTX,
                                      decltype(&EVP_CIPHER_CTX_free)>;

bool crypt(bool encrypt, QByteArray const &input, QByteArray const &key,
           QByteArray const &iv, QByteArray *output) {
    CipherContext context{EVP_CIPHER_CTX_new(), EVP_CIPHER_CTX_free};
    if (!context) {
        return false;
    }

    int ok = encrypt
        ? EVP_EncryptInit_ex(context.get(), EVP_aes_256_ctr(), nullptr,
              reinterpret_cast<unsigned char const *>(key.constData()),
              reinterpret_cast<unsigned char const *>(iv.constData()))
        : EVP_DecryptInit_ex(context.get(), EVP_aes_256_ctr(), nullptr,
              reinterpret_cast<unsigned char const *>(key.constData()),
              reinterpret_cast<unsigned char const *>(iv.constData()));
    if (ok != 1) {
        return false;
    }

    output->resize(input.size() + EVP_MAX_BLOCK_LENGTH);
    int written = 0;
    int finalWritten = 0;
    auto *out = reinterpret_cast<unsigned char *>(output->data());
    auto const *in = reinterpret_cast<unsigned char const *>(input.constData());
    ok = encrypt
        ? EVP_EncryptUpdate(context.get(), out, &written, in,
                            static_cast<int>(input.size()))
        : EVP_DecryptUpdate(context.get(), out, &written, in,
                            static_cast<int>(input.size()));
    if (ok != 1) {
        return false;
    }

    ok = encrypt
        ? EVP_EncryptFinal_ex(context.get(), out + written, &finalWritten)
        : EVP_DecryptFinal_ex(context.get(), out + written, &finalWritten);
    if (ok != 1) {
        return false;
    }
    output->resize(written + finalWritten);
    return true;
}
} // namespace

bool MessageEncryption::encrypt(QString const &plaintext,
                                QString const &keyHex, QString *ciphertextHex) {
    QByteArray key;
    if (!ciphertextHex || !decodeKey(keyHex, &key)) {
        return false;
    }

    QByteArray ciphertext;
    if (!crypt(true, plaintext.toUtf8(), key, fixedIv(), &ciphertext)) {
        return false;
    }

    // No version marker and no IV are transmitted in Mk-II.
    *ciphertextHex = QString::fromLatin1(ciphertext.toHex().toUpper());
    return true;
}

bool MessageEncryption::decrypt(QString const &ciphertextHex,
                                QString const &keyHex, QString *plaintext) {
    QByteArray key;
    if (!plaintext || !isHex(ciphertextHex) || !decodeKey(keyHex, &key)) {
        return false;
    }

    QByteArray decoded = QByteArray::fromHex(ciphertextHex.toLatin1());
    QByteArray output;
    if (!crypt(false, decoded, key, fixedIv(), &output)) {
        return false;
    }

    *plaintext = QString::fromUtf8(output);
    return true;
}
