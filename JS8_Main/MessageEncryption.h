#ifndef MESSAGEENCRYPTION_H
#define MESSAGEENCRYPTION_H

#include <QString>

/** Provides the versioned AES-256-CTR text-message envelope used by CGCall. */
class MessageEncryption final {
  public:
    /** Encrypts UTF-8 text using a 64-character hexadecimal AES-256 key. */
    static bool encrypt(QString const &plaintext, QString const &keyHex,
                        QString *envelope);

    /** Decrypts an ENC1 envelope using a 64-character hexadecimal key. */
    static bool decrypt(QString const &envelope, QString const &keyHex,
                        QString *plaintext);
};

#endif
