#ifndef MESSAGEENCRYPTION_H
#define MESSAGEENCRYPTION_H

#include <QString>

/**
 * Mk-II lab-only AES-256-CTR text encryption.
 * Uses a fixed all-zero IV and transmits ciphertext as hexadecimal only.
 * Reusing a CTR IV with the same key is insecure and must not be used for
 * operational or sensitive communications.
 */
class MessageEncryption final {
  public:
    /** Encrypts UTF-8 text with a 64-character hexadecimal AES-256 key. */
    static bool encrypt(QString const &plaintext, QString const &keyHex,
                        QString *ciphertextHex);

    /** Decrypts hexadecimal ciphertext using the same fixed test IV. */
    static bool decrypt(QString const &ciphertextHex, QString const &keyHex,
                        QString *plaintext);
};

#endif
