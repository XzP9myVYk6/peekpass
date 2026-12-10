#include "UpdateSignature.h"

#include <QCryptographicHash>

#ifdef Q_OS_WIN
#include <windows.h>
#include <bcrypt.h>

#include <algorithm>
#include <vector>
#endif

namespace
{
// Reads one DER length at `offset`. Only definite lengths up to 0xFFFF occur here.
bool readLength(const QByteArray& der, int& offset, int& length)
{
    if (offset >= der.size())
        return false;
    const auto first = static_cast<unsigned char>(der.at(offset++));
    if (first < 0x80) {
        length = first;
        return true;
    }
    const int count = first & 0x7f;
    if (count < 1 || count > 2 || offset + count > der.size())
        return false;
    length = 0;
    for (int index = 0; index < count; ++index)
        length = (length << 8) | static_cast<unsigned char>(der.at(offset++));
    // DER requires the shortest form.
    return length >= 0x80 && (count == 1 || length > 0xff);
}

bool readInteger(const QByteArray& der, int& offset, int coordinateBytes, QByteArray& out)
{
    if (offset >= der.size() || der.at(offset++) != 0x02)
        return false;
    int length = 0;
    if (!readLength(der, offset, length) || length < 1 || offset + length > der.size())
        return false;
    QByteArray value = der.mid(offset, length);
    offset += length;

    // ECDSA r and s are positive. A leading zero is only allowed to clear the sign bit.
    if (static_cast<unsigned char>(value.at(0)) & 0x80)
        return false;
    if (value.size() > 1 && value.at(0) == 0 && !(static_cast<unsigned char>(value.at(1)) & 0x80))
        return false;
    while (value.size() > 1 && value.at(0) == 0)
        value.remove(0, 1);
    if (value.size() > coordinateBytes)
        return false;

    out = QByteArray(coordinateBytes - value.size(), '\0') + value;
    return true;
}
}

namespace UpdateSignature
{
QByteArray derToP1363(const QByteArray& der, int coordinateBytes)
{
    int offset = 0;
    if (der.isEmpty() || der.at(offset++) != 0x30)
        return {};
    int sequenceLength = 0;
    if (!readLength(der, offset, sequenceLength) || offset + sequenceLength != der.size())
        return {};

    QByteArray r;
    QByteArray s;
    if (!readInteger(der, offset, coordinateBytes, r) || !readInteger(der, offset, coordinateBytes, s))
        return {};
    if (offset != der.size())
        return {};
    return r + s;
}

bool verifyP256(const QByteArray& publicKeyXY, const QByteArray& message, const QByteArray& derSignature)
{
    constexpr int CoordinateBytes = 32;
    const QByteArray signature = derToP1363(derSignature, CoordinateBytes);
    if (publicKeyXY.size() != 2 * CoordinateBytes || signature.size() != 2 * CoordinateBytes)
        return false;

#ifdef Q_OS_WIN
    QByteArray digest = QCryptographicHash::hash(message, QCryptographicHash::Sha256);

    BCRYPT_ALG_HANDLE algorithm = nullptr;
    if (!BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_ECDSA_P256_ALGORITHM, nullptr, 0)))
        return false;

    std::vector<unsigned char> blob(sizeof(BCRYPT_ECCKEY_BLOB) + publicKeyXY.size());
    auto* header = reinterpret_cast<BCRYPT_ECCKEY_BLOB*>(blob.data());
    header->dwMagic = BCRYPT_ECDSA_PUBLIC_P256_MAGIC;
    header->cbKey = CoordinateBytes;
    std::copy(publicKeyXY.cbegin(), publicKeyXY.cend(), blob.begin() + sizeof(BCRYPT_ECCKEY_BLOB));

    BCRYPT_KEY_HANDLE key = nullptr;
    bool verified = false;
    if (BCRYPT_SUCCESS(BCryptImportKeyPair(algorithm, nullptr, BCRYPT_ECCPUBLIC_BLOB, &key,
            blob.data(), static_cast<ULONG>(blob.size()), 0))) {
        QByteArray signatureCopy = signature;
        verified = BCRYPT_SUCCESS(BCryptVerifySignature(key, nullptr,
            reinterpret_cast<PUCHAR>(digest.data()), static_cast<ULONG>(digest.size()),
            reinterpret_cast<PUCHAR>(signatureCopy.data()), static_cast<ULONG>(signatureCopy.size()), 0));
        BCryptDestroyKey(key);
    }
    BCryptCloseAlgorithmProvider(algorithm, 0);
    return verified;
#else
    Q_UNUSED(message);
    return false;
#endif
}

bool verifyReleaseSignature(const QByteArray& message, const QByteArray& signatureFile)
{
    const auto decoded = QByteArray::fromBase64Encoding(signatureFile.trimmed(), QByteArray::AbortOnBase64DecodingErrors);
    if (!decoded)
        return false;
    return verifyP256(QByteArray::fromHex(PublicKeyHex), message, *decoded);
}
}
