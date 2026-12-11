#include "JS8_Main/MessageEncryption.h"

#include <QByteArray>
#include <QRegularExpression>

#include <memory>

#include <openssl/evp.h>
#include <openssl/rand.h>

namespace {
constexpr auto prefix = "ENC1:";
constexpr int keyBytes = 32;
constexpr int ivBytes = 16;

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

using CipherContext = std::unique_ptr<EVP_CIPHER_CTX,
                                      decltype(&EVP_CIPHER_CTX_free)>;
} // namespace

bool MessageEncryption::encrypt(QString const &plaintext,
                                QString const &keyHex, QString *envelope) {
    QByteArray key;
    if (!envelope || !decodeKey(keyHex, &key)) {
        return false;
    }

    QByteArray iv(ivBytes, '\0');
    if (RAND_bytes(reinterpret_cast<unsigned char *>(iv.data()),
                    static_cast<int>(iv.size())) != 1) {
        return false;
    }

    CipherContext context{EVP_CIPHER_CTX_new(), EVP_CIPHER_CTX_free};
    if (!context ||
        EVP_EncryptInit_ex(
            context.get(), EVP_aes_256_ctr(), nullptr,
            reinterpret_cast<unsigned char const *>(key.constData()),
            reinterpret_cast<unsigned char const *>(iv.constData())) != 1) {
        return false;
    }

    QByteArray input = plaintext.toUtf8();
    QByteArray output(input.size() + EVP_MAX_BLOCK_LENGTH, '\0');
    int written = 0;
    int finalWritten = 0;
    if (EVP_EncryptUpdate(
            context.get(), reinterpret_cast<unsigned char *>(output.data()),
            &written,
            reinterpret_cast<unsigned char const *>(input.constData()),
            static_cast<int>(input.size())) != 1 ||
        EVP_EncryptFinal_ex(
            context.get(),
            reinterpret_cast<unsigned char *>(output.data()) + written,
            &finalWritten) != 1) {
        return false;
    }

    output.resize(written + finalWritten);
    *envelope = QString::fromLatin1(prefix) +
                QString::fromLatin1(iv.toHex().toUpper()) +
                QString::fromLatin1(output.toHex().toUpper());
    return true;
}

bool MessageEncryption::decrypt(QString const &envelope,
                                QString const &keyHex, QString *plaintext) {
    QByteArray key;
    if (!plaintext || !envelope.startsWith(QLatin1String(prefix)) ||
        !decodeKey(keyHex, &key)) {
        return false;
    }

    auto const payload = envelope.mid(5);
    if (payload.size() < ivBytes * 2 || payload.size() % 2 != 0 ||
        !QRegularExpression(QStringLiteral("^[0-9A-Fa-f]+$"))
             .match(payload)
             .hasMatch()) {
        return false;
    }

    QByteArray decoded = QByteArray::fromHex(payload.toLatin1());
    if (decoded.size() < ivBytes) {
        return false;
    }
    QByteArray iv = decoded.left(ivBytes);
    QByteArray ciphertext = decoded.mid(ivBytes);

    CipherContext context{EVP_CIPHER_CTX_new(), EVP_CIPHER_CTX_free};
    if (!context ||
        EVP_DecryptInit_ex(
            context.get(), EVP_aes_256_ctr(), nullptr,
            reinterpret_cast<unsigned char const *>(key.constData()),
            reinterpret_cast<unsigned char const *>(iv.constData())) != 1) {
        return false;
    }

    QByteArray output(ciphertext.size() + EVP_MAX_BLOCK_LENGTH, '\0');
    int written = 0;
    int finalWritten = 0;
    if (EVP_DecryptUpdate(
            context.get(), reinterpret_cast<unsigned char *>(output.data()),
            &written,
            reinterpret_cast<unsigned char const *>(ciphertext.constData()),
            static_cast<int>(ciphertext.size())) != 1 ||
        EVP_DecryptFinal_ex(
            context.get(),
            reinterpret_cast<unsigned char *>(output.data()) + written,
            &finalWritten) != 1) {
        return false;
    }

    output.resize(written + finalWritten);
    *plaintext = QString::fromUtf8(output);
    return true;
}
