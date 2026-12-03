#pragma once
// 열기 암호가 걸린 .xlsx 풀기 (ECMA-376 Agile · Standard 암호화)
// 암호화된 엑셀은 OLE 복합 문서(CFB) 안에 EncryptionInfo · EncryptedPackage 스트림이 들어 있어요.

namespace Delivery {

using namespace System;
using namespace System::Collections::Generic;
using namespace System::IO;
using namespace System::Security::Cryptography;
using namespace System::Text;
using namespace System::Xml;

public ref class WrongPasswordException : Exception {
public:
    WrongPasswordException() : Exception(L"엑셀 암호가 맞지 않아요.") {}
};

ref class Cfb {
    array<Byte>^ data;
    int sectorSize, miniSectorSize;
    UInt32 miniCutoff;
    List<UInt32>^ fat;
    List<UInt32>^ miniFat;
    array<Byte>^ miniStream;

    literal UInt32 ENDOFCHAIN = 0xFFFFFFFEu;
    literal UInt32 FREESECT = 0xFFFFFFFFu;

    UInt32 U32(int at) { return BitConverter::ToUInt32(data, at); }
    int Offset(UInt32 sector) { return (int)((sector + 1) * (UInt32)sectorSize); }

    array<Byte>^ Chain(UInt32 start, List<UInt32>^ table, int unit, array<Byte>^ source, bool mini, Int64 size) {
        MemoryStream^ ms = gcnew MemoryStream();
        UInt32 s = start;
        int guard = 0;
        while (s != ENDOFCHAIN && s != FREESECT) {
            if (s >= (UInt32)table->Count || ++guard > 10000000) throw gcnew InvalidDataException(L"엑셀 파일 구조가 손상됐어요.");
            int off = mini ? (int)(s * (UInt32)unit) : Offset(s);
            int len = Math::Min(unit, source->Length - off);
            if (off < 0 || len <= 0) throw gcnew InvalidDataException(L"엑셀 파일 구조가 손상됐어요.");
            ms->Write(source, off, len);
            if (size >= 0 && ms->Length >= size) break;
            s = table[(int)s];
        }
        array<Byte>^ all = ms->ToArray();
        if (size >= 0 && all->Length > size) Array::Resize(all, (int)size);
        return all;
    }

public:
    Dictionary<String^, array<Byte>^>^ Streams;

    static bool IsCfb(array<Byte>^ bytes) {
        array<Byte>^ sig = gcnew array<Byte>{ 0xD0, 0xCF, 0x11, 0xE0, 0xA1, 0xB1, 0x1A, 0xE1 };
        if (bytes == nullptr || bytes->Length < 512) return false;
        for (int i = 0; i < 8; ++i) if (bytes[i] != sig[i]) return false;
        return true;
    }

    Cfb(array<Byte>^ bytes) {
        pendingMini = gcnew List<Tuple<String^, UInt32, Int64>^>();
        if (!IsCfb(bytes)) throw gcnew InvalidDataException(L"암호화된 엑셀 형식이 아니에요.");
        data = bytes;
        sectorSize = 1 << BitConverter::ToUInt16(data, 0x1E);
        miniSectorSize = 1 << BitConverter::ToUInt16(data, 0x20);
        UInt32 firstDir = U32(0x30);
        miniCutoff = U32(0x38);
        UInt32 firstMiniFat = U32(0x3C);
        UInt32 firstDifat = U32(0x44);
        UInt32 difatCount = U32(0x48);

        // FAT 섹터 목록 (머리말 109개 + DIFAT 사슬)
        List<UInt32>^ fatSectors = gcnew List<UInt32>();
        for (int i = 0; i < 109; ++i) {
            UInt32 s = U32(0x4C + i * 4);
            if (s != FREESECT && s != ENDOFCHAIN) fatSectors->Add(s);
        }
        UInt32 d = firstDifat;
        for (UInt32 k = 0; k < difatCount && d != ENDOFCHAIN && d != FREESECT; ++k) {
            int off = Offset(d);
            int per = sectorSize / 4 - 1;
            for (int i = 0; i < per; ++i) {
                UInt32 s = U32(off + i * 4);
                if (s != FREESECT && s != ENDOFCHAIN) fatSectors->Add(s);
            }
            d = U32(off + per * 4);
        }
        fat = gcnew List<UInt32>();
        for each (UInt32 s in fatSectors) {
            int off = Offset(s);
            for (int i = 0; i < sectorSize / 4 && off + i * 4 + 4 <= data->Length; ++i) fat->Add(U32(off + i * 4));
        }

        array<Byte>^ dir = Chain(firstDir, fat, sectorSize, data, false, -1);
        miniFat = gcnew List<UInt32>();
        if (firstMiniFat != ENDOFCHAIN && firstMiniFat != FREESECT) {
            array<Byte>^ mf = Chain(firstMiniFat, fat, sectorSize, data, false, -1);
            for (int i = 0; i + 4 <= mf->Length; i += 4) miniFat->Add(BitConverter::ToUInt32(mf, i));
        }

        Streams = gcnew Dictionary<String^, array<Byte>^>(StringComparer::OrdinalIgnoreCase);
        for (int e = 0; e + 128 <= dir->Length; e += 128) {
            int nameLen = BitConverter::ToUInt16(dir, e + 64);
            Byte type = dir[e + 66];
            if (nameLen < 2 || nameLen > 64) continue;
            String^ name = Encoding::Unicode->GetString(dir, e, nameLen - 2);
            UInt32 start = BitConverter::ToUInt32(dir, e + 116);
            Int64 size = (Int64)BitConverter::ToUInt32(dir, e + 120);
            if (type == 5) {           // 루트: 미니 스트림
                miniStream = Chain(start, fat, sectorSize, data, false, size);
            } else if (type == 2 && !Streams->ContainsKey(name)) {
                if (size < miniCutoff) Streams[name] = nullptr;   // 미니 스트림은 아래에서 읽어요
                else Streams[name] = Chain(start, fat, sectorSize, data, false, size);
                if (size < miniCutoff) pendingMini->Add(gcnew Tuple<String^, UInt32, Int64>(name, start, size));
            }
        }
        for each (Tuple<String^, UInt32, Int64>^ t in pendingMini)
            Streams[t->Item1] = miniStream == nullptr ? gcnew array<Byte>(0)
                : Chain(t->Item2, miniFat, miniSectorSize, miniStream, true, t->Item3);
    }

private:
    List<Tuple<String^, UInt32, Int64>^>^ pendingMini;
};

ref class OfficeCrypto abstract sealed {
    static HashAlgorithm^ Hash(String^ name) {
        String^ n = name->ToUpperInvariant()->Replace(L"-", L"");
        if (String::Equals(n, L"SHA1")) return gcnew SHA1Managed();
        if (String::Equals(n, L"SHA256")) return gcnew SHA256Managed();
        if (String::Equals(n, L"SHA384")) return gcnew SHA384Managed();
        if (String::Equals(n, L"SHA512")) return gcnew SHA512Managed();
        throw gcnew NotSupportedException(L"지원하지 않는 암호 해시: " + name);
    }

    static array<Byte>^ Concat(array<Byte>^ a, array<Byte>^ b) {
        array<Byte>^ r = gcnew array<Byte>(a->Length + b->Length);
        Buffer::BlockCopy(a, 0, r, 0, a->Length);
        Buffer::BlockCopy(b, 0, r, a->Length, b->Length);
        return r;
    }

    static array<Byte>^ Fit(array<Byte>^ v, int size, Byte pad) {
        array<Byte>^ r = gcnew array<Byte>(size);
        for (int i = 0; i < size; ++i) r[i] = i < v->Length ? v[i] : pad;
        return r;
    }

    static array<Byte>^ Decipher(array<Byte>^ key, array<Byte>^ iv, array<Byte>^ input, int offset, int count, CipherMode mode) {
        AesManaged^ aes = gcnew AesManaged();
        try {
            aes->Mode = mode;
            aes->Padding = PaddingMode::None;
            aes->KeySize = key->Length * 8;
            aes->Key = key;
            if (iv != nullptr) aes->IV = iv;
            int n = count - count % 16;
            ICryptoTransform^ t = aes->CreateDecryptor();
            return t->TransformFinalBlock(input, offset, n);
        } finally { delete aes; }
    }

    static bool Same(array<Byte>^ a, array<Byte>^ b, int n) {
        if (a->Length < n || b->Length < n) return false;
        int diff = 0;
        for (int i = 0; i < n; ++i) diff |= a[i] ^ b[i];
        return diff == 0;
    }

    static array<Byte>^ Derive(HashAlgorithm^ h, array<Byte>^ hv, int keyBytes, array<Byte>^ blockKey) {
        return Fit(h->ComputeHash(Concat(hv, blockKey)), keyBytes, 0x36);
    }

    static String^ Attr(XmlElement^ e, String^ name) {
        String^ v = e->GetAttribute(name);
        if (String::IsNullOrEmpty(v)) throw gcnew InvalidDataException(L"암호화 정보가 손상됐어요: " + name);
        return v;
    }

    static array<Byte>^ Agile(array<Byte>^ info, array<Byte>^ package, String^ password) {
        XmlDocument^ doc = gcnew XmlDocument();
        doc->XmlResolver = nullptr;
        String^ xml = Encoding::UTF8->GetString(info, 8, info->Length - 8)->TrimStart(L'﻿');
        doc->LoadXml(xml);
        XmlNamespaceManager^ ns = gcnew XmlNamespaceManager(doc->NameTable);
        ns->AddNamespace(L"e", L"http://schemas.microsoft.com/office/2006/encryption");
        ns->AddNamespace(L"p", L"http://schemas.microsoft.com/office/2006/keyEncryptor/password");
        XmlElement^ keyData = safe_cast<XmlElement^>(doc->SelectSingleNode(L"/e:encryption/e:keyData", ns));
        XmlElement^ enc = safe_cast<XmlElement^>(doc->SelectSingleNode(L"//p:encryptedKey", ns));
        if (keyData == nullptr || enc == nullptr) throw gcnew InvalidDataException(L"지원하지 않는 암호화 방식이에요.");

        int spin = Int32::Parse(Attr(enc, L"spinCount"));
        int keyBytes = Int32::Parse(Attr(enc, L"keyBits")) / 8;
        int block = Int32::Parse(Attr(enc, L"blockSize"));
        array<Byte>^ salt = Convert::FromBase64String(Attr(enc, L"saltValue"));
        HashAlgorithm^ h = Hash(Attr(enc, L"hashAlgorithm"));

        array<Byte>^ hv = h->ComputeHash(Concat(salt, Encoding::Unicode->GetBytes(password)));
        array<Byte>^ buf = gcnew array<Byte>(4 + hv->Length);
        for (int i = 0; i < spin; ++i) {
            buf[0] = (Byte)i; buf[1] = (Byte)(i >> 8); buf[2] = (Byte)(i >> 16); buf[3] = (Byte)(i >> 24);
            Buffer::BlockCopy(hv, 0, buf, 4, hv->Length);
            hv = h->ComputeHash(buf);
        }
        array<Byte>^ iv = Fit(salt, block, 0x36);

        array<Byte>^ vIn = Convert::FromBase64String(Attr(enc, L"encryptedVerifierHashInput"));
        array<Byte>^ vHash = Convert::FromBase64String(Attr(enc, L"encryptedVerifierHashValue"));
        array<Byte>^ kVal = Convert::FromBase64String(Attr(enc, L"encryptedKeyValue"));
        array<Byte>^ input = Decipher(Derive(h, hv, keyBytes, gcnew array<Byte>{ 0xfe, 0xa7, 0xd2, 0x76, 0x3b, 0x4b, 0x9e, 0x79 }), iv, vIn, 0, vIn->Length, CipherMode::CBC);
        array<Byte>^ expected = Decipher(Derive(h, hv, keyBytes, gcnew array<Byte>{ 0xd7, 0xaa, 0x0f, 0x6d, 0x30, 0x61, 0x34, 0x4e }), iv, vHash, 0, vHash->Length, CipherMode::CBC);
        array<Byte>^ actual = h->ComputeHash(input, 0, salt->Length);
        if (!Same(actual, expected, actual->Length)) throw gcnew WrongPasswordException();
        array<Byte>^ secret = Decipher(Derive(h, hv, keyBytes, gcnew array<Byte>{ 0x14, 0x6e, 0x0b, 0xe7, 0xab, 0xac, 0xd0, 0xd6 }), iv, kVal, 0, kVal->Length, CipherMode::CBC);

        int dataKeyBytes = Int32::Parse(Attr(keyData, L"keyBits")) / 8;
        int dataBlock = Int32::Parse(Attr(keyData, L"blockSize"));
        array<Byte>^ dataSalt = Convert::FromBase64String(Attr(keyData, L"saltValue"));
        HashAlgorithm^ dh = Hash(Attr(keyData, L"hashAlgorithm"));
        array<Byte>^ key = Fit(secret, dataKeyBytes, 0);

        Int64 size = BitConverter::ToInt64(package, 0);
        if (size < 0 || size > package->Length) throw gcnew InvalidDataException(L"암호화된 내용이 손상됐어요.");
        MemoryStream^ out = gcnew MemoryStream((int)size);
        array<Byte>^ idx = gcnew array<Byte>(4);
        for (int seg = 0, off = 8; off < package->Length && out->Length < size; ++seg, off += 4096) {
            idx[0] = (Byte)seg; idx[1] = (Byte)(seg >> 8); idx[2] = (Byte)(seg >> 16); idx[3] = (Byte)(seg >> 24);
            array<Byte>^ segIv = Fit(dh->ComputeHash(Concat(dataSalt, idx)), dataBlock, 0x36);
            int len = Math::Min(4096, package->Length - off);
            array<Byte>^ plain = Decipher(key, segIv, package, off, len, CipherMode::CBC);
            out->Write(plain, 0, plain->Length);
        }
        array<Byte>^ result = out->ToArray();
        if (result->Length > size) Array::Resize(result, (int)size);
        return result;
    }

    static array<Byte>^ Standard(array<Byte>^ info, array<Byte>^ package, String^ password) {
        int headerSize = (int)BitConverter::ToUInt32(info, 8);
        int h = 12;
        int keyBits = (int)BitConverter::ToUInt32(info, h + 16);
        int v = h + headerSize;
        int saltSize = (int)BitConverter::ToUInt32(info, v);
        array<Byte>^ salt = gcnew array<Byte>(saltSize);
        Buffer::BlockCopy(info, v + 4, salt, 0, saltSize);
        array<Byte>^ encVerifier = gcnew array<Byte>(16);
        Buffer::BlockCopy(info, v + 4 + saltSize, encVerifier, 0, 16);
        int hashSize = (int)BitConverter::ToUInt32(info, v + 20 + saltSize);
        int encHashLen = info->Length - (v + 24 + saltSize);
        array<Byte>^ encHash = gcnew array<Byte>(Math::Min(32, encHashLen));
        Buffer::BlockCopy(info, v + 24 + saltSize, encHash, 0, encHash->Length);

        SHA1Managed^ sha = gcnew SHA1Managed();
        array<Byte>^ hv = sha->ComputeHash(Concat(salt, Encoding::Unicode->GetBytes(password)));
        array<Byte>^ buf = gcnew array<Byte>(4 + hv->Length);
        for (int i = 0; i < 50000; ++i) {
            buf[0] = (Byte)i; buf[1] = (Byte)(i >> 8); buf[2] = (Byte)(i >> 16); buf[3] = (Byte)(i >> 24);
            Buffer::BlockCopy(hv, 0, buf, 4, hv->Length);
            hv = sha->ComputeHash(buf);
        }
        hv = sha->ComputeHash(Concat(hv, gcnew array<Byte>(4)));
        array<Byte>^ b1 = gcnew array<Byte>(64);
        array<Byte>^ b2 = gcnew array<Byte>(64);
        for (int i = 0; i < 64; ++i) {
            Byte x = i < hv->Length ? hv[i] : (Byte)0;
            b1[i] = (Byte)(0x36 ^ x); b2[i] = (Byte)(0x5c ^ x);
        }
        array<Byte>^ key = Fit(Concat(sha->ComputeHash(b1), sha->ComputeHash(b2)), keyBits / 8, 0);

        array<Byte>^ verifier = Decipher(key, nullptr, encVerifier, 0, 16, CipherMode::ECB);
        array<Byte>^ expected = Decipher(key, nullptr, encHash, 0, encHash->Length, CipherMode::ECB);
        if (!Same(sha->ComputeHash(verifier), expected, Math::Min(hashSize, 20))) throw gcnew WrongPasswordException();

        Int64 size = BitConverter::ToInt64(package, 0);
        array<Byte>^ plain = Decipher(key, nullptr, package, 8, package->Length - 8, CipherMode::ECB);
        if (size >= 0 && plain->Length > size) Array::Resize(plain, (int)size);
        return plain;
    }

public:
    static bool IsEncrypted(array<Byte>^ bytes) { return Cfb::IsCfb(bytes); }

    static array<Byte>^ Decrypt(array<Byte>^ bytes, String^ password) {
        Cfb^ cfb = gcnew Cfb(bytes);
        array<Byte>^ info;
        array<Byte>^ package;
        if (!cfb->Streams->TryGetValue(L"EncryptionInfo", info) || !cfb->Streams->TryGetValue(L"EncryptedPackage", package)
            || info == nullptr || package == nullptr || info->Length < 8 || package->Length < 8)
            throw gcnew InvalidDataException(L"암호화된 .xlsx가 아니에요. 예전 .xls 파일이면 엑셀에서 .xlsx로 저장해 주세요.");
        int major = BitConverter::ToUInt16(info, 0), minor = BitConverter::ToUInt16(info, 2);
        if (major == 4 && minor == 4) return Agile(info, package, password);
        if ((major == 2 || major == 3 || major == 4) && minor == 2) return Standard(info, package, password);
        throw gcnew NotSupportedException(String::Format(L"지원하지 않는 암호화 방식이에요 ({0}.{1}).", major, minor));
    }
};

} // namespace Delivery
