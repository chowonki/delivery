// 열기 암호가 걸린 .xlsx 풀기 (ECMA-376 Agile · Standard 암호화)
// 암호화된 엑셀은 OLE 복합 문서(CFB) 안에 EncryptionInfo · EncryptedPackage 스트림이 들어 있어요.
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Security.Cryptography;
using System.Text;
using System.Xml;

namespace DeliveryCheck
{
    sealed class WrongPasswordException : Exception
    {
        public WrongPasswordException() : base("엑셀 암호가 맞지 않아요.") { }
    }

    // OLE 복합 문서에서 스트림 꺼내기
    sealed class Cfb
    {
        const uint EndOfChain = 0xFFFFFFFE, FreeSect = 0xFFFFFFFF;
        readonly byte[] data;
        readonly int sectorSize, miniSectorSize;
        readonly List<uint> fat = new List<uint>(), miniFat = new List<uint>();
        byte[] miniStream;
        public readonly Dictionary<string, byte[]> Streams = new Dictionary<string, byte[]>(StringComparer.OrdinalIgnoreCase);

        public static bool IsCfb(byte[] b) =>
            b != null && b.Length >= 512 && b.Take(8).SequenceEqual(new byte[] { 0xD0, 0xCF, 0x11, 0xE0, 0xA1, 0xB1, 0x1A, 0xE1 });

        uint U32(int at) => BitConverter.ToUInt32(data, at);
        int Offset(uint sector) => (int)((sector + 1) * (uint)sectorSize);

        byte[] Chain(uint start, List<uint> table, int unit, byte[] source, bool mini, long size)
        {
            var ms = new MemoryStream();
            uint s = start;
            int guard = 0;
            while (s != EndOfChain && s != FreeSect)
            {
                if (s >= (uint)table.Count || ++guard > 10_000_000) throw new InvalidDataException("엑셀 파일 구조가 손상됐어요.");
                int off = mini ? (int)(s * (uint)unit) : Offset(s);
                int len = Math.Min(unit, source.Length - off);
                if (off < 0 || len <= 0) throw new InvalidDataException("엑셀 파일 구조가 손상됐어요.");
                ms.Write(source, off, len);
                if (size >= 0 && ms.Length >= size) break;
                s = table[(int)s];
            }
            var all = ms.ToArray();
            if (size >= 0 && all.Length > size) Array.Resize(ref all, (int)size);
            return all;
        }

        public Cfb(byte[] bytes)
        {
            if (!IsCfb(bytes)) throw new InvalidDataException("암호화된 엑셀 형식이 아니에요.");
            data = bytes;
            sectorSize = 1 << BitConverter.ToUInt16(data, 0x1E);
            miniSectorSize = 1 << BitConverter.ToUInt16(data, 0x20);
            uint firstDir = U32(0x30), miniCutoff = U32(0x38), firstMiniFat = U32(0x3C), firstDifat = U32(0x44), difatCount = U32(0x48);

            // FAT 섹터 목록 (머리말 109개 + DIFAT 사슬)
            var fatSectors = new List<uint>();
            for (int i = 0; i < 109; i++)
            {
                uint s = U32(0x4C + i * 4);
                if (s != FreeSect && s != EndOfChain) fatSectors.Add(s);
            }
            uint d = firstDifat;
            for (uint k = 0; k < difatCount && d != EndOfChain && d != FreeSect; k++)
            {
                int off = Offset(d), per = sectorSize / 4 - 1;
                for (int i = 0; i < per; i++)
                {
                    uint s = U32(off + i * 4);
                    if (s != FreeSect && s != EndOfChain) fatSectors.Add(s);
                }
                d = U32(off + per * 4);
            }
            foreach (uint s in fatSectors)
            {
                int off = Offset(s);
                for (int i = 0; i < sectorSize / 4 && off + i * 4 + 4 <= data.Length; i++) fat.Add(U32(off + i * 4));
            }

            byte[] dir = Chain(firstDir, fat, sectorSize, data, false, -1);
            if (firstMiniFat != EndOfChain && firstMiniFat != FreeSect)
            {
                byte[] mf = Chain(firstMiniFat, fat, sectorSize, data, false, -1);
                for (int i = 0; i + 4 <= mf.Length; i += 4) miniFat.Add(BitConverter.ToUInt32(mf, i));
            }

            var pendingMini = new List<(string Name, uint Start, long Size)>();
            for (int e = 0; e + 128 <= dir.Length; e += 128)
            {
                int nameLen = BitConverter.ToUInt16(dir, e + 64);
                byte type = dir[e + 66];
                if (nameLen < 2 || nameLen > 64) continue;
                string name = Encoding.Unicode.GetString(dir, e, nameLen - 2);
                uint start = BitConverter.ToUInt32(dir, e + 116);
                long size = BitConverter.ToUInt32(dir, e + 120);
                if (type == 5) miniStream = Chain(start, fat, sectorSize, data, false, size);   // 루트: 미니 스트림
                else if (type == 2 && !Streams.ContainsKey(name))
                {
                    if (size < miniCutoff) { Streams[name] = null; pendingMini.Add((name, start, size)); }
                    else Streams[name] = Chain(start, fat, sectorSize, data, false, size);
                }
            }
            foreach (var t in pendingMini)
                Streams[t.Name] = miniStream == null ? new byte[0] : Chain(t.Start, miniFat, miniSectorSize, miniStream, true, t.Size);
        }
    }

    static class OfficeCrypto
    {
        static HashAlgorithm Hash(string name)
        {
            switch (name.ToUpperInvariant().Replace("-", ""))
            {
                case "SHA1": return new SHA1Managed();
                case "SHA256": return new SHA256Managed();
                case "SHA384": return new SHA384Managed();
                case "SHA512": return new SHA512Managed();
                default: throw new NotSupportedException("지원하지 않는 암호 해시: " + name);
            }
        }

        static byte[] Concat(byte[] a, byte[] b) => a.Concat(b).ToArray();
        static byte[] Le32(int i) => BitConverter.GetBytes(i);   // 리틀 엔디언

        static byte[] Fit(byte[] v, int size, byte pad)
        {
            var r = new byte[size];
            for (int i = 0; i < size; i++) r[i] = i < v.Length ? v[i] : pad;
            return r;
        }

        static byte[] Decipher(byte[] key, byte[] iv, byte[] input, int offset, int count, CipherMode mode)
        {
            using (var aes = new AesManaged { Mode = mode, Padding = PaddingMode.None, KeySize = key.Length * 8, Key = key })
            {
                if (iv != null) aes.IV = iv;
                using (var t = aes.CreateDecryptor())
                    return t.TransformFinalBlock(input, offset, count - count % 16);
            }
        }

        static bool Same(byte[] a, byte[] b, int n)
        {
            if (a.Length < n || b.Length < n) return false;
            int diff = 0;
            for (int i = 0; i < n; i++) diff |= a[i] ^ b[i];
            return diff == 0;
        }

        static string Attr(XmlElement e, string name)
        {
            string v = e.GetAttribute(name);
            if (string.IsNullOrEmpty(v)) throw new InvalidDataException("암호화 정보가 손상됐어요: " + name);
            return v;
        }

        static byte[] Agile(byte[] info, byte[] package, string password)
        {
            var doc = new XmlDocument { XmlResolver = null };
            doc.LoadXml(Encoding.UTF8.GetString(info, 8, info.Length - 8).TrimStart('\uFEFF'));
            var ns = new XmlNamespaceManager(doc.NameTable);
            ns.AddNamespace("e", "http://schemas.microsoft.com/office/2006/encryption");
            ns.AddNamespace("p", "http://schemas.microsoft.com/office/2006/keyEncryptor/password");
            var keyData = doc.SelectSingleNode("/e:encryption/e:keyData", ns) as XmlElement;
            var enc = doc.SelectSingleNode("//p:encryptedKey", ns) as XmlElement;
            if (keyData == null || enc == null) throw new InvalidDataException("지원하지 않는 암호화 방식이에요.");

            int spin = int.Parse(Attr(enc, "spinCount"));
            int keyBytes = int.Parse(Attr(enc, "keyBits")) / 8;
            int block = int.Parse(Attr(enc, "blockSize"));
            byte[] salt = Convert.FromBase64String(Attr(enc, "saltValue"));
            using (var h = Hash(Attr(enc, "hashAlgorithm")))
            {
                byte[] hv = h.ComputeHash(Concat(salt, Encoding.Unicode.GetBytes(password)));
                byte[] buf = new byte[4 + hv.Length];
                for (int i = 0; i < spin; i++)
                {
                    Buffer.BlockCopy(Le32(i), 0, buf, 0, 4);
                    Buffer.BlockCopy(hv, 0, buf, 4, hv.Length);
                    hv = h.ComputeHash(buf);
                }
                byte[] Derive(byte[] blockKey) => Fit(h.ComputeHash(Concat(hv, blockKey)), keyBytes, 0x36);
                byte[] iv = Fit(salt, block, 0x36);

                byte[] vIn = Convert.FromBase64String(Attr(enc, "encryptedVerifierHashInput"));
                byte[] vHash = Convert.FromBase64String(Attr(enc, "encryptedVerifierHashValue"));
                byte[] kVal = Convert.FromBase64String(Attr(enc, "encryptedKeyValue"));
                byte[] input = Decipher(Derive(new byte[] { 0xfe, 0xa7, 0xd2, 0x76, 0x3b, 0x4b, 0x9e, 0x79 }), iv, vIn, 0, vIn.Length, CipherMode.CBC);
                byte[] expected = Decipher(Derive(new byte[] { 0xd7, 0xaa, 0x0f, 0x6d, 0x30, 0x61, 0x34, 0x4e }), iv, vHash, 0, vHash.Length, CipherMode.CBC);
                byte[] actual = h.ComputeHash(input, 0, salt.Length);
                if (!Same(actual, expected, actual.Length)) throw new WrongPasswordException();
                byte[] secret = Decipher(Derive(new byte[] { 0x14, 0x6e, 0x0b, 0xe7, 0xab, 0xac, 0xd0, 0xd6 }), iv, kVal, 0, kVal.Length, CipherMode.CBC);

                int dataKeyBytes = int.Parse(Attr(keyData, "keyBits")) / 8;
                int dataBlock = int.Parse(Attr(keyData, "blockSize"));
                byte[] dataSalt = Convert.FromBase64String(Attr(keyData, "saltValue"));
                byte[] key = Fit(secret, dataKeyBytes, 0);

                long size = BitConverter.ToInt64(package, 0);
                if (size < 0 || size > package.Length) throw new InvalidDataException("암호화된 내용이 손상됐어요.");
                var output = new MemoryStream((int)size);
                using (var dh = Hash(Attr(keyData, "hashAlgorithm")))
                    for (int seg = 0, off = 8; off < package.Length && output.Length < size; seg++, off += 4096)
                    {
                        byte[] segIv = Fit(dh.ComputeHash(Concat(dataSalt, Le32(seg))), dataBlock, 0x36);
                        byte[] plain = Decipher(key, segIv, package, off, Math.Min(4096, package.Length - off), CipherMode.CBC);
                        output.Write(plain, 0, plain.Length);
                    }
                var result = output.ToArray();
                if (result.Length > size) Array.Resize(ref result, (int)size);
                return result;
            }
        }

        static byte[] Standard(byte[] info, byte[] package, string password)
        {
            int headerSize = (int)BitConverter.ToUInt32(info, 8);
            int keyBits = (int)BitConverter.ToUInt32(info, 12 + 16);
            int v = 12 + headerSize;
            int saltSize = (int)BitConverter.ToUInt32(info, v);
            byte[] salt = info.Skip(v + 4).Take(saltSize).ToArray();
            byte[] encVerifier = info.Skip(v + 4 + saltSize).Take(16).ToArray();
            int hashSize = (int)BitConverter.ToUInt32(info, v + 20 + saltSize);
            byte[] encHash = info.Skip(v + 24 + saltSize).Take(32).ToArray();

            using (var sha = new SHA1Managed())
            {
                byte[] hv = sha.ComputeHash(Concat(salt, Encoding.Unicode.GetBytes(password)));
                for (int i = 0; i < 50000; i++) hv = sha.ComputeHash(Concat(Le32(i), hv));
                hv = sha.ComputeHash(Concat(hv, new byte[4]));
                byte[] b1 = new byte[64], b2 = new byte[64];
                for (int i = 0; i < 64; i++)
                {
                    byte x = i < hv.Length ? hv[i] : (byte)0;
                    b1[i] = (byte)(0x36 ^ x); b2[i] = (byte)(0x5c ^ x);
                }
                byte[] key = Fit(Concat(sha.ComputeHash(b1), sha.ComputeHash(b2)), keyBits / 8, 0);

                byte[] verifier = Decipher(key, null, encVerifier, 0, 16, CipherMode.ECB);
                byte[] expected = Decipher(key, null, encHash, 0, encHash.Length, CipherMode.ECB);
                if (!Same(sha.ComputeHash(verifier), expected, Math.Min(hashSize, 20))) throw new WrongPasswordException();

                long size = BitConverter.ToInt64(package, 0);
                byte[] plain = Decipher(key, null, package, 8, package.Length - 8, CipherMode.ECB);
                if (size >= 0 && plain.Length > size) Array.Resize(ref plain, (int)size);
                return plain;
            }
        }

        public static bool IsEncrypted(byte[] bytes) => Cfb.IsCfb(bytes);

        public static byte[] Decrypt(byte[] bytes, string password)
        {
            var cfb = new Cfb(bytes);
            if (!cfb.Streams.TryGetValue("EncryptionInfo", out byte[] info) || !cfb.Streams.TryGetValue("EncryptedPackage", out byte[] package)
                || info == null || package == null || info.Length < 8 || package.Length < 8)
                throw new InvalidDataException("암호화된 .xlsx가 아니에요. 예전 .xls 파일이면 엑셀에서 .xlsx로 저장해 주세요.");
            int major = BitConverter.ToUInt16(info, 0), minor = BitConverter.ToUInt16(info, 2);
            if (major == 4 && minor == 4) return Agile(info, package, password);
            if ((major == 2 || major == 3 || major == 4) && minor == 2) return Standard(info, package, password);
            throw new NotSupportedException($"지원하지 않는 암호화 방식이에요 ({major}.{minor}).");
        }
    }
}
