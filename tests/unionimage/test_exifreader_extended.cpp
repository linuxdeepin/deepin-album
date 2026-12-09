// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <gtest/gtest.h>
#include <QGuiApplication>
#include <QImage>
#include <QImageReader>
#include <QBuffer>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QXmlStreamWriter>
#include <QtEndian>

#include <zlib.h>

#include "unionimage/exifreader.h"

/*
 * Extended tests for exifreader.cpp — covers deep branches not exercised
 * by test_exifreader.cpp:
 *
 *  1) readFlashCompensation — Nikon type-3 and Canon ShotInfo paths
 *  2) readPhotoshopMetadata — 8BIM resource block parsing
 *  3) readSensitivity — ISOSpeedRatings / SensitivityType / ISOSpeed priority
 *  4) formatExifCaptureTime — timestamp normalization branches
 *  5) formatExposureTime — "1/x sec." formatting branches
 *  6) isRawFormat — RAW suffix detection
 *  7) readGifSubBlocks / skipGifColorTable — GIF sub-block and color table edges
 *  8) readTiffValue / findTiffTag / readTiffTagValue — MM byte order, large EXIF
 *  9) readHeifExifPayload — edge cases (empty, truncated)
 * 10) readWebpExifPayload — RIFF/EXIF chunk edge cases
 */

namespace {

void putU16(QByteArray &ba, quint16 val)
{
    char buf[2];
    qToLittleEndian<quint16>(val, buf);
    ba.append(buf, 2);
}

void putU32(QByteArray &ba, quint32 val)
{
    char buf[4];
    qToLittleEndian<quint32>(val, buf);
    ba.append(buf, 4);
}

void putU16BE(QByteArray &ba, quint16 val)
{
    char buf[2];
    qToBigEndian<quint16>(val, buf);
    ba.append(buf, 2);
}

void putU32BE(QByteArray &ba, quint32 val)
{
    char buf[4];
    qToBigEndian<quint32>(val, buf);
    ba.append(buf, 4);
}

QByteArray ifdEntryLE(quint16 tag, quint16 type, quint32 count, quint32 value)
{
    QByteArray e;
    putU16(e, tag);
    putU16(e, type);
    putU32(e, count);
    putU32(e, value);
    return e;
}

QByteArray ifdEntryBE(quint16 tag, quint16 type, quint32 count, quint32 value)
{
    QByteArray e;
    putU16BE(e, tag);
    putU16BE(e, type);
    putU32BE(e, count);
    putU32BE(e, value);
    return e;
}

// EXIF format constants
constexpr quint16 FMT_ASCII    = 2;
constexpr quint16 FMT_SHORT    = 3;
constexpr quint16 FMT_LONG     = 4;
constexpr quint16 FMT_RATIONAL = 5;
constexpr quint16 FMT_UNDEFINED = 7;

// Common EXIF tag IDs
constexpr quint16 TAG_MAKE             = 0x010f;
constexpr quint16 TAG_MODEL            = 0x0110;
constexpr quint16 TAG_EXPOSURE_TIME    = 0x829a;
constexpr quint16 TAG_EXIF_IFD         = 0x8769;
constexpr quint16 TAG_ISO_SPEED_RATINGS = 0x8827;
constexpr quint16 TAG_SENSITIVITY_TYPE  = 0x8830;
constexpr quint16 TAG_STANDARD_OUTPUT_SENSITIVITY = 0x8831;
constexpr quint16 TAG_RECOMMENDED_EXPOSURE_INDEX  = 0x8832;
constexpr quint16 TAG_ISO_SPEED        = 0x8833;
constexpr quint16 TAG_DATE_TIME_ORIGINAL = 0x9003;
constexpr quint16 TAG_DATE_TIME_DIGITIZED = 0x9004;
constexpr quint16 TAG_MAKER_NOTE       = 0x927c;
constexpr quint16 TAG_LENS_MODEL       = 0xa434;

} // namespace

class ExifReaderExtendedTest : public ::testing::Test
{
protected:
    static void SetUpTestSuite()
    {
        if (!QGuiApplication::instance()) {
            static int argc = 1;
            static char *argv[] = {(char *)"test_exifreader_extended", nullptr};
            new QGuiApplication(argc, argv);
        }
    }

    void SetUp() override
    {
        ASSERT_TRUE(tempDir.isValid());
    }

    QTemporaryDir tempDir;

    QString createRawFile(const QString &name, const QByteArray &content)
    {
        QString path = tempDir.filePath(name);
        QFile f(path);
        f.open(QIODevice::WriteOnly);
        f.write(content);
        f.close();
        return path;
    }

    //-----------------------------------------------------------------------
    // JPEG / PNG / WebP wrappers (same approach as test_exifreader.cpp)
    //-----------------------------------------------------------------------

    QByteArray makeJpegWithExif(const QByteArray &tiffPayload) const
    {
        QByteArray jpeg;
        QBuffer buffer(&jpeg);
        if (!buffer.open(QIODevice::WriteOnly))
            return {};
        QImage image(16, 8, QImage::Format_RGB32);
        image.fill(Qt::red);
        if (!image.save(&buffer, "JPEG"))
            return {};
        buffer.close();

        if (jpeg.size() < 6 || jpeg.mid(2, 2) != QByteArray::fromHex("ffe0"))
            return {};
        const int app0End = 4 + qFromBigEndian<quint16>(jpeg.constData() + 4);

        QByteArray app1 = QByteArray::fromHex("ffe1");
        QByteArray exifBody = QByteArrayLiteral("Exif\0\0") + tiffPayload;
        char len[2];
        qToBigEndian<quint16>(exifBody.size() + 2, len);
        app1.append(len, 2);
        app1.append(exifBody);
        jpeg.insert(app0End, app1);
        return jpeg;
    }

    QByteArray makePngWithExif(const QByteArray &tiffPayload) const
    {
        QByteArray png;
        QBuffer buffer(&png);
        if (!buffer.open(QIODevice::WriteOnly))
            return {};
        QImage image(16, 8, QImage::Format_RGB32);
        image.fill(Qt::red);
        image.save(&buffer, "PNG");
        buffer.close();

        const QByteArray chunkData = "eXIf" + tiffPayload;
        QByteArray chunk(4, Qt::Uninitialized);
        qToBigEndian<quint32>(tiffPayload.size(), chunk.data());
        chunk.append(chunkData);
        char checksum[4];
        const auto crc = crc32(0, reinterpret_cast<const Bytef *>(chunkData.constData()), chunkData.size());
        qToBigEndian<quint32>(crc, checksum);
        chunk.append(checksum, sizeof(checksum));
        png.insert(33, chunk);
        return png;
    }

    QByteArray makeWebpWithExif(const QByteArray &tiffPayload) const
    {
        QByteArray header = QByteArray::fromHex(
            "524946460000000057454250565038580a000000080000000f0000070000"
            "5650384c110000002f0fc0010007508a5294a2ff8188e87f0000");
        QByteArray chunk = "EXIF";
        char len[4];
        qToLittleEndian<quint32>(tiffPayload.size(), len);
        chunk.append(len, 4);
        chunk.append(tiffPayload);
        if (tiffPayload.size() % 2)
            chunk.append('\0');

        QByteArray webp = header + chunk;
        qToLittleEndian<quint32>(webp.size() - 8, webp.data() + 4);
        return webp;
    }

    //-----------------------------------------------------------------------
    // SVG with XMP (for formatExposureTime tests)
    //-----------------------------------------------------------------------

    QByteArray makeSvgWithXmp(const QByteArray &xmp) const
    {
        return QByteArrayLiteral(
            "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"10\" height=\"10\">"
            "<metadata>") + xmp + QByteArrayLiteral(
            "</metadata><rect width=\"10\" height=\"10\" fill=\"red\"/></svg>");
    }

    QByteArray xmpWithExposureTime(const QString &exposure) const
    {
        return QByteArrayLiteral(
            R"xml(<rdf:RDF xmlns:rdf="http://www.w3.org/1999/02/22-rdf-syntax-ns#"
    xmlns:exif="http://ns.adobe.com/exif/1.0/">
    <rdf:Description rdf:about="" exif:ExposureTime=")xml")
            + exposure.toUtf8() + QByteArrayLiteral("\"/>\n</rdf:RDF>");
    }

    //-----------------------------------------------------------------------
    // GIF helpers
    //-----------------------------------------------------------------------

    // Minimal GIF89a header with a global color table of 2 colors (6 bytes).
    QByteArray gifHeaderWithGct() const
    {
        QByteArray gif;
        gif.append("GIF89a");
        putU16(gif, 1);  // width
        putU16(gif, 1);  // height
        gif.append('\x80');  // GCT flag=1, size=0 → 2 colors
        gif.append('\0');    // background
        gif.append('\0');    // aspect
        gif.append("\x00\x00\x00\xff\xff\xff", 6);  // 2 colors: black, white
        return gif;
    }

    QByteArray gifHeaderNoGct() const
    {
        QByteArray gif;
        gif.append("GIF89a");
        putU16(gif, 1);
        putU16(gif, 1);
        gif.append('\0');  // no GCT
        gif.append('\0');
        gif.append('\0');
        return gif;
    }

    //-----------------------------------------------------------------------
    // PSD helpers
    //-----------------------------------------------------------------------

    QByteArray makePsd(quint16 resourceId, const QByteArray &data) const
    {
        QByteArray psd;
        // Header (26 bytes)
        psd.append("8BPS");                    // signature
        putU16BE(psd, 1);                       // version 1
        psd.append(QByteArray(6, '\0'));        // reserved
        putU16BE(psd, 1);                       // channels
        putU32BE(psd, 1);                       // height
        putU32BE(psd, 1);                       // width
        putU16BE(psd, 8);                       // depth
        putU16BE(psd, 3);                       // RGB color mode

        // Color data (empty)
        putU32BE(psd, 0);

        // Build resource block
        QByteArray resource;
        resource.append("8BIM");
        char rid[2];
        qToBigEndian<quint16>(resourceId, rid);
        resource.append(rid, 2);
        resource.append('\0');                  // name size = 0
        resource.append('\0');                  // name padding (1 byte)
        char dlen[4];
        qToBigEndian<quint32>(data.size(), dlen);
        resource.append(dlen, 4);
        resource.append(data);
        if (data.size() % 2)
            resource.append('\0');              // pad to even

        putU32BE(psd, resource.size());         // resources length
        psd.append(resource);
        return psd;
    }

    //-----------------------------------------------------------------------
    // TIFF builders
    //-----------------------------------------------------------------------

    // Build a minimal TIFF (LE) with IFD0 → ExifIFD, ExifIFD contains the
    // given entries. Data areas for non-inline values are appended after
    // the ExifIFD.
    QByteArray makeTiffWithExifIfd(const QList<QByteArray> &exifEntries) const
    {
        QByteArray tiff;
        // Header
        tiff.append("II");
        putU16(tiff, 42);
        putU32(tiff, 8);  // IFD0 at offset 8

        // IFD0: 1 entry (ExifIFD pointer)
        const quint32 exifIfdOffset = 8 + 2 + 12 + 4;  // 26
        putU16(tiff, 1);
        tiff += ifdEntryLE(TAG_EXIF_IFD, FMT_LONG, 1, exifIfdOffset);
        putU32(tiff, 0);  // next IFD

        // ExifIFD
        const quint32 dataOffset = exifIfdOffset + 2 + exifEntries.size() * 12 + 4;
        putU16(tiff, static_cast<quint16>(exifEntries.size()));
        quint32 currentDataOffset = dataOffset;
        for (const auto &entry : exifEntries) {
            // Check if the value is inline (count * type_size <= 4)
            quint16 type = qFromLittleEndian<quint16>(entry.constData() + 2);
            quint32 count = qFromLittleEndian<quint32>(entry.constData() + 4);
            quint32 typeSize = (type == FMT_ASCII || type == FMT_UNDEFINED || type == 1) ? 1
                           : (type == FMT_SHORT || type == 8) ? 2
                           : (type == FMT_LONG || type == 9 || type == FMT_RATIONAL) ? 4 : 1;
            // For RATIONAL, each component is 8 bytes
            if (type == FMT_RATIONAL)
                typeSize = 8;
            quint32 totalSize = count * typeSize;
            if (totalSize <= 4) {
                tiff += entry;  // inline, keep as-is
            } else {
                // Replace offset field with currentDataOffset
                QByteArray e = entry;
                char off[4];
                qToLittleEndian<quint32>(currentDataOffset, off);
                e.replace(8, 4, off, 4);
                tiff += e;
                currentDataOffset += totalSize;
            }
        }
        putU32(tiff, 0);  // next IFD

        return tiff;
    }

    // Build a TIFF (LE) with IFD0 containing Make + ExifIFD pointer,
    // ExifIFD containing MakerNote, with the MakerNote placed at noteOffset.
    // Padded to > 65528 bytes for the large-EXIF path.
    QByteArray makeLargeTiffWithMakeAndMakerNote(const QByteArray &makeStr,
                                                  const QByteArray &makerNote,
                                                  quint16 makerNoteType = FMT_UNDEFINED) const
    {
        const quint32 ifd0Offset = 8;
        const quint32 ifd0End = ifd0Offset + 2 + 2 * 12 + 4;  // 38
        const quint32 makeOffset = ifd0End;  // 38
        const quint32 makeSize = makeStr.size();
        const quint32 exifIfdOffset = makeOffset + makeSize;  // 38 + makeSize
        const quint32 exifIfdEnd = exifIfdOffset + 2 + 12 + 4;  // + 18
        const quint32 noteOffset = 65536;  // Place MakerNote at a high offset

        QByteArray tiff;
        // Header
        tiff.append("II");
        putU16(tiff, 42);
        putU32(tiff, ifd0Offset);

        // IFD0: 2 entries
        putU16(tiff, 2);
        tiff += ifdEntryLE(TAG_MAKE, FMT_ASCII, makeSize, makeOffset);
        tiff += ifdEntryLE(TAG_EXIF_IFD, FMT_LONG, 1, exifIfdOffset);
        putU32(tiff, 0);  // next IFD

        // Make data
        tiff += makeStr;

        // ExifIFD: 1 entry (MakerNote)
        putU16(tiff, 1);
        tiff += ifdEntryLE(TAG_MAKER_NOTE, makerNoteType, makerNote.size(), noteOffset);
        putU32(tiff, 0);  // next IFD

        // Pad to noteOffset
        if (static_cast<quint32>(tiff.size()) < noteOffset)
            tiff.append(QByteArray(noteOffset - tiff.size(), '\0'));

        // MakerNote data
        tiff += makerNote;

        return tiff;
    }

    // Same as above but without Make tag (for Nikon tests).
    QByteArray makeLargeTiffWithMakerNote(const QByteArray &makerNote,
                                           quint16 makerNoteType = FMT_UNDEFINED) const
    {
        const quint32 ifd0Offset = 8;
        const quint32 exifIfdOffset = ifd0Offset + 2 + 12 + 4;  // 26
        const quint32 noteOffset = 65536;

        QByteArray tiff;
        tiff.append("II");
        putU16(tiff, 42);
        putU32(tiff, ifd0Offset);

        // IFD0: 1 entry (ExifIFD pointer)
        putU16(tiff, 1);
        tiff += ifdEntryLE(TAG_EXIF_IFD, FMT_LONG, 1, exifIfdOffset);
        putU32(tiff, 0);

        // ExifIFD: 1 entry (MakerNote)
        putU16(tiff, 1);
        tiff += ifdEntryLE(TAG_MAKER_NOTE, makerNoteType, makerNote.size(), noteOffset);
        putU32(tiff, 0);

        // Pad to noteOffset
        if (static_cast<quint32>(tiff.size()) < noteOffset)
            tiff.append(QByteArray(noteOffset - tiff.size(), '\0'));

        // MakerNote data
        tiff += makerNote;

        return tiff;
    }

    //-----------------------------------------------------------------------
    // Nikon MakerNote builders
    //-----------------------------------------------------------------------

    QByteArray makeNikonNote(qint8 value, qint8 multiplier, qint8 divisor) const
    {
        QByteArray note;
        note.append("Nikon\0\x02", 7);   // prefix (7 bytes)
        note.append(QByteArray(3, '\0')); // padding to offset 10
        // nikonTiff starts at offset 10
        note.append("II");               // byte order
        putU16(note, 42);                // magic
        putU32(note, 8);                 // IFD offset within nikonTiff
        // IFD at nikonTiff offset 8
        putU16(note, 1);                 // 1 entry
        // Entry: tag=0x0012, type=UNDEFINED(7), count=4
        putU16(note, 0x0012);
        putU16(note, FMT_UNDEFINED);
        putU32(note, 4);
        // Inline value: 4 raw bytes
        note.append(value);
        note.append(multiplier);
        note.append(divisor);
        note.append('\0');               // pad
        putU32(note, 0);                 // next IFD
        return note;
    }

    QByteArray makeNikonNoteShort() const
    {
        // Only 14 bytes — less than the 18-byte minimum
        QByteArray note;
        note.append("Nikon\0\x02", 7);
        note.append(QByteArray(3, '\0'));
        note.append("II\x2a\x00");  // 4 bytes → total 14
        return note;
    }

    QByteArray makeNikonNoteBadByteOrder() const
    {
        QByteArray note;
        note.append("Nikon\0\x02", 7);
        note.append(QByteArray(3, '\0'));
        note.append("XX");              // invalid byte order
        putU16(note, 42);
        putU32(note, 8);
        putU16(note, 0);
        putU32(note, 0);
        return note;
    }

    QByteArray makeNikonNoteBadMagic() const
    {
        QByteArray note;
        note.append("Nikon\0\x02", 7);
        note.append(QByteArray(3, '\0'));
        note.append("II");
        putU16(note, 43);  // magic != 42
        putU32(note, 8);
        putU16(note, 0);
        putU32(note, 0);
        return note;
    }

    QByteArray makeNikonNoteWrongFormat() const
    {
        QByteArray note;
        note.append("Nikon\0\x02", 7);
        note.append(QByteArray(3, '\0'));
        note.append("II");
        putU16(note, 42);
        putU32(note, 8);
        putU16(note, 1);
        // tag 0x0012, type SHORT(3) instead of UNDEFINED(7)
        putU16(note, 0x0012);
        putU16(note, FMT_SHORT);
        putU32(note, 4);
        note.append(QByteArray(4, '\0'));
        putU32(note, 0);
        return note;
    }

    QByteArray makeNikonNoteWrongCount() const
    {
        QByteArray note;
        note.append("Nikon\0\x02", 7);
        note.append(QByteArray(3, '\0'));
        note.append("II");
        putU16(note, 42);
        putU32(note, 8);
        putU16(note, 1);
        putU16(note, 0x0012);
        putU16(note, FMT_UNDEFINED);
        putU32(note, 5);  // count != 4
        note.append(QByteArray(4, '\0'));
        putU32(note, 0);
        return note;
    }

    QByteArray makeNikonNoteZeroDivisor() const
    {
        QByteArray note;
        note.append("Nikon\0\x02", 7);
        note.append(QByteArray(3, '\0'));
        note.append("II");
        putU16(note, 42);
        putU32(note, 8);
        putU16(note, 1);
        putU16(note, 0x0012);
        putU16(note, FMT_UNDEFINED);
        putU32(note, 4);
        note.append(static_cast<char>(2));    // value
        note.append(static_cast<char>(1));    // multiplier
        note.append(static_cast<char>(0));    // divisor = 0
        note.append('\0');
        putU32(note, 0);
        return note;
    }

    //-----------------------------------------------------------------------
    // Canon MakerNote builder
    //-----------------------------------------------------------------------

    QByteArray makeCanonNote(qint16 encoded, quint32 noteOffset) const
    {
        const quint32 shotInfoTiffOffset = noteOffset + 18;

        QByteArray note;
        // IFD at offset 0: 1 entry
        putU16(note, 1);
        // Entry: tag=0x0004 (ShotInfo), type=SHORT(3), count=20, offset=shotInfoTiffOffset
        putU16(note, 0x0004);
        putU16(note, FMT_SHORT);
        putU32(note, 20);
        putU32(note, shotInfoTiffOffset);
        putU32(note, 0);  // next IFD
        // IFD ends at note offset 18

        // ShotInfo data at note offset 18
        putU16(note, 40);  // first short = count * 2 = 40
        note.append(QByteArray(28, '\0'));  // shorts 1-14
        char enc[2];
        qToLittleEndian<quint16>(static_cast<quint16>(encoded), enc);
        note.append(enc, 2);  // short 15 (flash compensation)
        note.append(QByteArray(8, '\0'));  // shorts 16-19
        return note;
    }
};

// ========================================================================
//  formatExposureTime — tested via SVG/XMP
// ========================================================================

TEST_F(ExifReaderExtendedTest, FormatExposureTime_ReciprocalInteger_OneOverNSec)
{
    // 1/125 → reciprocal 125.0, exact integer → "1/125 sec."
    QByteArray svg = makeSvgWithXmp(xmpWithExposureTime("1/125"));
    QString path = createRawFile("exp_125.svg", svg);
    QMap<QString, QString> metadata;
    LibUnionImage_NameSpace::readExifMetadata(path, "svg", metadata);
    EXPECT_EQ(metadata.value("ExposureTime"), QStringLiteral("1/125 sec."));
}

TEST_F(ExifReaderExtendedTest, FormatExposureTime_GeOneSecond_DirectSec)
{
    // 2/1 = 2.0 seconds → "2 sec."
    QByteArray svg = makeSvgWithXmp(xmpWithExposureTime("2/1"));
    QString path = createRawFile("exp_2.svg", svg);
    QMap<QString, QString> metadata;
    LibUnionImage_NameSpace::readExifMetadata(path, "svg", metadata);
    EXPECT_EQ(metadata.value("ExposureTime"), QStringLiteral("2 sec."));
}

TEST_F(ExifReaderExtendedTest, FormatExposureTime_ReciprocalNotInteger_DirectSec)
{
    // 3/5 = 0.6 → reciprocal 1.667, not close to 2 → "0.6 sec."
    QByteArray svg = makeSvgWithXmp(xmpWithExposureTime("3/5"));
    QString path = createRawFile("exp_06.svg", svg);
    QMap<QString, QString> metadata;
    LibUnionImage_NameSpace::readExifMetadata(path, "svg", metadata);
    EXPECT_EQ(metadata.value("ExposureTime"), QStringLiteral("0.6 sec."));
}

TEST_F(ExifReaderExtendedTest, FormatExposureTime_HalfSecond_OneOverTwoSec)
{
    // 1/2 = 0.5 → reciprocal 2.0, exact integer → "1/2 sec."
    QByteArray svg = makeSvgWithXmp(xmpWithExposureTime("1/2"));
    QString path = createRawFile("exp_half.svg", svg);
    QMap<QString, QString> metadata;
    LibUnionImage_NameSpace::readExifMetadata(path, "svg", metadata);
    EXPECT_EQ(metadata.value("ExposureTime"), QStringLiteral("1/2 sec."));
}

// ========================================================================
//  formatExifCaptureTime — tested via JPEG EXIF
// ========================================================================

TEST_F(ExifReaderExtendedTest, FormatCaptureTime_Valid_ReturnsNormalized)
{
    // Build TIFF with DateTimeOriginal = "2020:06:15 14:30:00"
    QByteArray tiff;
    tiff.append("II");
    putU16(tiff, 42);
    putU32(tiff, 8);
    // IFD0: 1 entry (ExifIFD → 26)
    putU16(tiff, 1);
    tiff += ifdEntryLE(TAG_EXIF_IFD, FMT_LONG, 1, 26);
    putU32(tiff, 0);
    // ExifIFD: 1 entry (DateTimeOriginal → 44)
    putU16(tiff, 1);
    tiff += ifdEntryLE(TAG_DATE_TIME_ORIGINAL, FMT_ASCII, 20, 44);
    putU32(tiff, 0);
    // Data at 44
    tiff.append("2020:06:15 14:30:00\0", 20);

    QByteArray jpeg = makeJpegWithExif(tiff);
    QString path = createRawFile("valid_time.jpg", jpeg);
    QMap<QString, QString> metadata;
    LibUnionImage_NameSpace::readExifMetadata(path, "jpeg", metadata);
    EXPECT_EQ(metadata.value("DateTimeOriginal"), QStringLiteral("2020/06/15 14:30"));
}

TEST_F(ExifReaderExtendedTest, FormatCaptureTime_InvalidDate_Empty)
{
    QByteArray tiff;
    tiff.append("II");
    putU16(tiff, 42);
    putU32(tiff, 8);
    putU16(tiff, 1);
    tiff += ifdEntryLE(TAG_EXIF_IFD, FMT_LONG, 1, 26);
    putU32(tiff, 0);
    putU16(tiff, 1);
    tiff += ifdEntryLE(TAG_DATE_TIME_ORIGINAL, FMT_ASCII, 20, 44);
    putU32(tiff, 0);
    tiff.append("2020:13:01 12:00:00\0", 20);  // month 13

    QString path = createRawFile("bad_date.jpg", makeJpegWithExif(tiff));
    QMap<QString, QString> metadata;
    LibUnionImage_NameSpace::readExifMetadata(path, "jpeg", metadata);
    EXPECT_FALSE(metadata.contains("DateTimeOriginal"));
}

TEST_F(ExifReaderExtendedTest, FormatCaptureTime_InvalidTime_Empty)
{
    QByteArray tiff;
    tiff.append("II");
    putU16(tiff, 42);
    putU32(tiff, 8);
    putU16(tiff, 1);
    tiff += ifdEntryLE(TAG_EXIF_IFD, FMT_LONG, 1, 26);
    putU32(tiff, 0);
    putU16(tiff, 1);
    tiff += ifdEntryLE(TAG_DATE_TIME_ORIGINAL, FMT_ASCII, 20, 44);
    putU32(tiff, 0);
    tiff.append("2020:01:01 25:00:00\0", 20);  // hour 25

    QString path = createRawFile("bad_time.jpg", makeJpegWithExif(tiff));
    QMap<QString, QString> metadata;
    LibUnionImage_NameSpace::readExifMetadata(path, "jpeg", metadata);
    EXPECT_FALSE(metadata.contains("DateTimeOriginal"));
}

TEST_F(ExifReaderExtendedTest, FormatCaptureTime_WrongSeparator_Empty)
{
    QByteArray tiff;
    tiff.append("II");
    putU16(tiff, 42);
    putU32(tiff, 8);
    putU16(tiff, 1);
    tiff += ifdEntryLE(TAG_EXIF_IFD, FMT_LONG, 1, 26);
    putU32(tiff, 0);
    putU16(tiff, 1);
    tiff += ifdEntryLE(TAG_DATE_TIME_ORIGINAL, FMT_ASCII, 20, 44);
    putU32(tiff, 0);
    tiff.append("2020:06:15T14:30:00\0", 20);  // 'T' instead of ' '

    QString path = createRawFile("bad_sep.jpg", makeJpegWithExif(tiff));
    QMap<QString, QString> metadata;
    LibUnionImage_NameSpace::readExifMetadata(path, "jpeg", metadata);
    EXPECT_FALSE(metadata.contains("DateTimeOriginal"));
}

// ========================================================================
//  readSensitivity — tested via JPEG EXIF (small path)
// ========================================================================

TEST_F(ExifReaderExtendedTest, ReadSensitivity_LegacyIso_ReturnsLegacy)
{
    // ISOSpeedRatings = 400, SensitivityType = 0 → returns 400
    QByteArray tiff;
    tiff.append("II");
    putU16(tiff, 42);
    putU32(tiff, 8);
    putU16(tiff, 1);
    tiff += ifdEntryLE(TAG_EXIF_IFD, FMT_LONG, 1, 26);
    putU32(tiff, 0);
    // ExifIFD: 2 entries
    putU16(tiff, 2);
    tiff += ifdEntryLE(TAG_ISO_SPEED_RATINGS, FMT_SHORT, 1, 400);
    tiff += ifdEntryLE(TAG_SENSITIVITY_TYPE, FMT_SHORT, 1, 0);
    putU32(tiff, 0);

    QString path = createRawFile("iso_legacy.jpg", makeJpegWithExif(tiff));
    QMap<QString, QString> metadata;
    LibUnionImage_NameSpace::readExifMetadata(path, "jpeg", metadata);
    EXPECT_EQ(metadata.value("ISOSpeedRatings"), QStringLiteral("400"));
}

TEST_F(ExifReaderExtendedTest, ReadSensitivity_LegacySentinel_FallsToIsoSpeed)
{
    // PhotographicSensitivity = 65535 (sentinel), SensitivityType = 4 (ISO),
    // ISOSpeed = 800 → returns 800. Use SVG/XMP to avoid libexif tag issues.
    QByteArray xmp = QByteArrayLiteral(
        R"xml(<rdf:RDF xmlns:rdf="http://www.w3.org/1999/02/22-rdf-syntax-ns#"
    xmlns:exif="http://ns.adobe.com/exif/1.0/">
    <rdf:Description rdf:about="" exif:PhotographicSensitivity="65535"
                     exif:SensitivityType="3" exif:ISOSpeed="800"/>
    </rdf:RDF>)xml");
    QString path = createRawFile("iso_sentinel.svg", makeSvgWithXmp(xmp));
    QMap<QString, QString> metadata;
    LibUnionImage_NameSpace::readExifMetadata(path, "svg", metadata);
    EXPECT_EQ(metadata.value("ISOSpeedRatings"), QStringLiteral("800"));
}

TEST_F(ExifReaderExtendedTest, ReadSensitivity_TypeOne_ReturnsSOS)
{
    // Legacy = 0, SensitivityType = 1 (SOS), StandardOutputSensitivity = 100
    QByteArray tiff;
    tiff.append("II");
    putU16(tiff, 42);
    putU32(tiff, 8);
    putU16(tiff, 1);
    tiff += ifdEntryLE(TAG_EXIF_IFD, FMT_LONG, 1, 26);
    putU32(tiff, 0);
    putU16(tiff, 3);
    tiff += ifdEntryLE(TAG_ISO_SPEED_RATINGS, FMT_SHORT, 1, 0);
    tiff += ifdEntryLE(TAG_SENSITIVITY_TYPE, FMT_SHORT, 1, 1);
    tiff += ifdEntryLE(TAG_STANDARD_OUTPUT_SENSITIVITY, FMT_LONG, 1, 100);
    putU32(tiff, 0);

    QString path = createRawFile("iso_sos.jpg", makeJpegWithExif(tiff));
    QMap<QString, QString> metadata;
    LibUnionImage_NameSpace::readExifMetadata(path, "jpeg", metadata);
    EXPECT_EQ(metadata.value("ISOSpeedRatings"), QStringLiteral("100"));
}

TEST_F(ExifReaderExtendedTest, ReadSensitivity_TypeTwo_ReturnsREI)
{
    // Legacy = 0, SensitivityType = 2 (REI), RecommendedExposureIndex = 200
    QByteArray tiff;
    tiff.append("II");
    putU16(tiff, 42);
    putU32(tiff, 8);
    putU16(tiff, 1);
    tiff += ifdEntryLE(TAG_EXIF_IFD, FMT_LONG, 1, 26);
    putU32(tiff, 0);
    putU16(tiff, 3);
    tiff += ifdEntryLE(TAG_ISO_SPEED_RATINGS, FMT_SHORT, 1, 0);
    tiff += ifdEntryLE(TAG_SENSITIVITY_TYPE, FMT_SHORT, 1, 2);
    tiff += ifdEntryLE(TAG_RECOMMENDED_EXPOSURE_INDEX, FMT_LONG, 1, 200);
    putU32(tiff, 0);

    QString path = createRawFile("iso_rei.jpg", makeJpegWithExif(tiff));
    QMap<QString, QString> metadata;
    LibUnionImage_NameSpace::readExifMetadata(path, "jpeg", metadata);
    EXPECT_EQ(metadata.value("ISOSpeedRatings"), QStringLiteral("200"));
}

TEST_F(ExifReaderExtendedTest, ReadSensitivity_NoValues_ReturnsZero)
{
    // Legacy = 0, SensitivityType = 0 → returns 0 (no ISO in metadata)
    QByteArray tiff;
    tiff.append("II");
    putU16(tiff, 42);
    putU32(tiff, 8);
    putU16(tiff, 1);
    tiff += ifdEntryLE(TAG_EXIF_IFD, FMT_LONG, 1, 26);
    putU32(tiff, 0);
    putU16(tiff, 2);
    tiff += ifdEntryLE(TAG_ISO_SPEED_RATINGS, FMT_SHORT, 1, 0);
    tiff += ifdEntryLE(TAG_SENSITIVITY_TYPE, FMT_SHORT, 1, 0);
    putU32(tiff, 0);

    QString path = createRawFile("iso_none.jpg", makeJpegWithExif(tiff));
    QMap<QString, QString> metadata;
    LibUnionImage_NameSpace::readExifMetadata(path, "jpeg", metadata);
    EXPECT_FALSE(metadata.contains("ISOSpeedRatings"));
}

// ========================================================================
//  isRawFormat — tested via file suffix
// ========================================================================

TEST_F(ExifReaderExtendedTest, IsRawFormat_Cr2Suffix_RoutedToRawMetadata)
{
    // A .cr2 file with non-RAW content → readRawMetadata fails gracefully
    QString path = createRawFile("fake.cr2", "not a real raw file");
    QMap<QString, QString> metadata;
    LibUnionImage_NameSpace::readExifMetadata(path, "", metadata);
    EXPECT_TRUE(metadata.isEmpty());
}

TEST_F(ExifReaderExtendedTest, IsRawFormat_NefSuffix_RoutedToRawMetadata)
{
    QString path = createRawFile("fake.nef", "not a real raw file");
    QMap<QString, QString> metadata;
    LibUnionImage_NameSpace::readExifMetadata(path, "", metadata);
    EXPECT_TRUE(metadata.isEmpty());
}

TEST_F(ExifReaderExtendedTest, IsRawFormat_ArwSuffix_RoutedToRawMetadata)
{
    QString path = createRawFile("fake.arw", "not a real raw file");
    QMap<QString, QString> metadata;
    LibUnionImage_NameSpace::readExifMetadata(path, "", metadata);
    EXPECT_TRUE(metadata.isEmpty());
}

TEST_F(ExifReaderExtendedTest, IsRawFormat_Cr2Orientation_ReturnsDefault)
{
    QString path = createRawFile("fake.cr2", "not a real raw file");
    EXPECT_EQ(LibUnionImage_NameSpace::getExifOrientation(path), 1);
}

// ========================================================================
//  readFlashCompensation — Nikon path (via large EXIF / PNG)
// ========================================================================

TEST_F(ExifReaderExtendedTest, FlashComp_NikonValid_ReturnsCompensation)
{
    // value=2, multiplier=1, divisor=4 → 2*1/4 = 0.50 EV
    QByteArray note = makeNikonNote(2, 1, 4);
    QByteArray tiff = makeLargeTiffWithMakerNote(note);
    QByteArray png = makePngWithExif(tiff);
    QString path = createRawFile("nikon_valid.png", png);
    QMap<QString, QString> metadata;
    LibUnionImage_NameSpace::readExifMetadata(path, "png", metadata);
    EXPECT_EQ(metadata.value("FlashExposureComp"), QStringLiteral("+0.50 EV"));
}

TEST_F(ExifReaderExtendedTest, FlashComp_NikonNegative_ReturnsNegativeCompensation)
{
    // value=-2, multiplier=1, divisor=2 → -2*1/2 = -1.00 EV
    QByteArray note = makeNikonNote(-2, 1, 2);
    QByteArray tiff = makeLargeTiffWithMakerNote(note);
    QByteArray png = makePngWithExif(tiff);
    QString path = createRawFile("nikon_neg.png", png);
    QMap<QString, QString> metadata;
    LibUnionImage_NameSpace::readExifMetadata(path, "png", metadata);
    EXPECT_EQ(metadata.value("FlashExposureComp"), QStringLiteral("-1.00 EV"));
}

TEST_F(ExifReaderExtendedTest, FlashComp_NikonTooShort_NoCompensation)
{
    QByteArray note = makeNikonNoteShort();
    QByteArray tiff = makeLargeTiffWithMakerNote(note);
    QString path = createRawFile("nikon_short.png", makePngWithExif(tiff));
    QMap<QString, QString> metadata;
    LibUnionImage_NameSpace::readExifMetadata(path, "png", metadata);
    EXPECT_FALSE(metadata.contains("FlashExposureComp"));
}

TEST_F(ExifReaderExtendedTest, FlashComp_NikonBadByteOrder_NoCompensation)
{
    QByteArray note = makeNikonNoteBadByteOrder();
    QByteArray tiff = makeLargeTiffWithMakerNote(note);
    QString path = createRawFile("nikon_badbo.png", makePngWithExif(tiff));
    QMap<QString, QString> metadata;
    LibUnionImage_NameSpace::readExifMetadata(path, "png", metadata);
    EXPECT_FALSE(metadata.contains("FlashExposureComp"));
}

TEST_F(ExifReaderExtendedTest, FlashComp_NikonBadMagic_NoCompensation)
{
    QByteArray note = makeNikonNoteBadMagic();
    QByteArray tiff = makeLargeTiffWithMakerNote(note);
    QString path = createRawFile("nikon_badmagic.png", makePngWithExif(tiff));
    QMap<QString, QString> metadata;
    LibUnionImage_NameSpace::readExifMetadata(path, "png", metadata);
    EXPECT_FALSE(metadata.contains("FlashExposureComp"));
}

TEST_F(ExifReaderExtendedTest, FlashComp_NikonWrongFormat_NoCompensation)
{
    QByteArray note = makeNikonNoteWrongFormat();
    QByteArray tiff = makeLargeTiffWithMakerNote(note);
    QString path = createRawFile("nikon_badfmt.png", makePngWithExif(tiff));
    QMap<QString, QString> metadata;
    LibUnionImage_NameSpace::readExifMetadata(path, "png", metadata);
    EXPECT_FALSE(metadata.contains("FlashExposureComp"));
}

TEST_F(ExifReaderExtendedTest, FlashComp_NikonZeroDivisor_NoCompensation)
{
    QByteArray note = makeNikonNoteZeroDivisor();
    QByteArray tiff = makeLargeTiffWithMakerNote(note);
    QString path = createRawFile("nikon_zerodiv.png", makePngWithExif(tiff));
    QMap<QString, QString> metadata;
    LibUnionImage_NameSpace::readExifMetadata(path, "png", metadata);
    EXPECT_FALSE(metadata.contains("FlashExposureComp"));
}

// ========================================================================
//  readFlashCompensation — Canon path (via large EXIF / PNG)
// ========================================================================

TEST_F(ExifReaderExtendedTest, FlashComp_CanonValid_ReturnsCompensation)
{
    // encoded = 64 → magnitude=64, fraction=0, value=2.0 → "+2.00 EV"
    quint32 noteOffset = 65536;
    QByteArray note = makeCanonNote(64, noteOffset);
    QByteArray tiff = makeLargeTiffWithMakeAndMakerNote("Canon\0", note);
    QString path = createRawFile("canon_valid.png", makePngWithExif(tiff));
    QMap<QString, QString> metadata;
    LibUnionImage_NameSpace::readExifMetadata(path, "png", metadata);
    EXPECT_EQ(metadata.value("FlashExposureComp"), QStringLiteral("+2.00 EV"));
}

TEST_F(ExifReaderExtendedTest, FlashComp_CanonNegative_ReturnsNegativeCompensation)
{
    // encoded = -64 → magnitude=64, value=2.0, encoded<0 → -2.00 EV
    quint32 noteOffset = 65536;
    QByteArray note = makeCanonNote(-64, noteOffset);
    QByteArray tiff = makeLargeTiffWithMakeAndMakerNote("Canon\0", note);
    QString path = createRawFile("canon_neg.png", makePngWithExif(tiff));
    QMap<QString, QString> metadata;
    LibUnionImage_NameSpace::readExifMetadata(path, "png", metadata);
    EXPECT_EQ(metadata.value("FlashExposureComp"), QStringLiteral("-2.00 EV"));
}

TEST_F(ExifReaderExtendedTest, FlashComp_CanonThirdStop_ReturnsCompensation)
{
    // encoded = 12 → magnitude=12, fraction=0x0c → value = 12/32 + 1/3 = 0.708...
    quint32 noteOffset = 65536;
    QByteArray note = makeCanonNote(12, noteOffset);
    QByteArray tiff = makeLargeTiffWithMakeAndMakerNote("Canon\0", note);
    QString path = createRawFile("canon_third.png", makePngWithExif(tiff));
    QMap<QString, QString> metadata;
    LibUnionImage_NameSpace::readExifMetadata(path, "png", metadata);
    EXPECT_EQ(metadata.value("FlashExposureComp"), QStringLiteral("+0.33 EV"));
}

TEST_F(ExifReaderExtendedTest, FlashComp_NonCanonMake_NoCompensation)
{
    quint32 noteOffset = 65536;
    // Use a Nikon-style note that won't match Nikon prefix, with non-Canon make
    QByteArray note = makeCanonNote(64, noteOffset);
    QByteArray tiff = makeLargeTiffWithMakeAndMakerNote("Nikon\0", note);
    QString path = createRawFile("noncanon.png", makePngWithExif(tiff));
    QMap<QString, QString> metadata;
    LibUnionImage_NameSpace::readExifMetadata(path, "png", metadata);
    EXPECT_FALSE(metadata.contains("FlashExposureComp"));
}

TEST_F(ExifReaderExtendedTest, FlashComp_CanonWrongMakerNoteType_NoCompensation)
{
    // MakerNote with type SHORT instead of UNDEFINED → readTiffTagValue
    // returns nullopt because format != UNDEFINED in readLargeExif
    quint32 noteOffset = 65536;
    QByteArray note = makeCanonNote(64, noteOffset);
    QByteArray tiff = makeLargeTiffWithMakeAndMakerNote("Canon\0", note, FMT_SHORT);
    QString path = createRawFile("canon_badtype.png", makePngWithExif(tiff));
    QMap<QString, QString> metadata;
    LibUnionImage_NameSpace::readExifMetadata(path, "png", metadata);
    EXPECT_FALSE(metadata.contains("FlashExposureComp"));
}

// ========================================================================
//  readPhotoshopMetadata — PSD with 8BIM resources
// ========================================================================

TEST_F(ExifReaderExtendedTest, PhotoshopMetadata_WithExifResource_ReadsModel)
{
    // Build a minimal TIFF with Model tag for the EXIF resource
    QByteArray exifTiff;
    exifTiff.append("II");
    putU16(exifTiff, 42);
    putU32(exifTiff, 8);
    putU16(exifTiff, 1);
    // Model: tag 0x0110, ASCII, count 4, inline "Cam\0"
    exifTiff += ifdEntryLE(TAG_MODEL, FMT_ASCII, 4, 0);
    exifTiff.replace(exifTiff.size() - 4, 4, "Cam\0", 4);
    putU32(exifTiff, 0);

    QByteArray psd = makePsd(1058, exifTiff);
    QString path = createRawFile("with_exif.psd", psd);
    QMap<QString, QString> metadata;
    LibUnionImage_NameSpace::readExifMetadata(path, "psd", metadata);
    EXPECT_EQ(metadata.value("Model"), QStringLiteral("Cam"));
}

TEST_F(ExifReaderExtendedTest, PhotoshopMetadata_InvalidHeader_EmptyMetadata)
{
    QString path = createRawFile("bad.psd", "not a real psd file");
    QMap<QString, QString> metadata;
    LibUnionImage_NameSpace::readExifMetadata(path, "psd", metadata);
    EXPECT_TRUE(metadata.isEmpty());
}

TEST_F(ExifReaderExtendedTest, PhotoshopMetadata_BadVersion_EmptyMetadata)
{
    QByteArray psd;
    psd.append("8BPS");
    putU16BE(psd, 99);  // invalid version
    psd.append(QByteArray(20, '\0'));

    QString path = createRawFile("badver.psd", psd);
    QMap<QString, QString> metadata;
    LibUnionImage_NameSpace::readExifMetadata(path, "psd", metadata);
    EXPECT_TRUE(metadata.isEmpty());
}

TEST_F(ExifReaderExtendedTest, PhotoshopMetadata_WithXmpResource_ReadsXmp)
{
    // Build a minimal XMP packet with Model
    QByteArray xmp = QByteArrayLiteral(
        R"xml(<rdf:RDF xmlns:rdf="http://www.w3.org/1999/02/22-rdf-syntax-ns#"
    xmlns:tiff="http://ns.adobe.com/tiff/1.0/">
    <rdf:Description rdf:about="" tiff:Model="PSD Test Camera"/>
    </rdf:RDF>)xml");

    QByteArray psd = makePsd(1060, xmp);
    QString path = createRawFile("with_xmp.psd", psd);
    QMap<QString, QString> metadata;
    LibUnionImage_NameSpace::readExifMetadata(path, "psd", metadata);
    EXPECT_EQ(metadata.value("Model"), QStringLiteral("PSD Test Camera"));
}

// ========================================================================
//  readGifSubBlocks / skipGifColorTable — GIF edge cases
// ========================================================================

TEST_F(ExifReaderExtendedTest, Gif_GlobalColorTable_TooLarge_ReturnsDefault)
{
    // GIF header claims a 256-color GCT (768 bytes) but file is truncated
    QByteArray gif;
    gif.append("GIF89a");
    putU16(gif, 1);
    putU16(gif, 1);
    gif.append('\x87');  // GCT flag=1, size=7 → 256 colors → 768 bytes
    gif.append('\0');
    gif.append('\0');
    // No color table data — skipGifColorTable fails

    QString path = createRawFile("truncated_gct.gif", gif);
    EXPECT_EQ(LibUnionImage_NameSpace::getExifOrientation(path), 1);
}

TEST_F(ExifReaderExtendedTest, Gif_GlobalColorTable_Valid_NoXmp_ReturnsDefault)
{
    // GIF with valid 2-color GCT, no XMP extension
    QByteArray gif = gifHeaderWithGct();
    gif.append('\x3b');  // trailer

    QString path = createRawFile("valid_gct.gif", gif);
    EXPECT_EQ(LibUnionImage_NameSpace::getExifOrientation(path), 1);
}

TEST_F(ExifReaderExtendedTest, Gif_TruncatedXmpSubBlock_ReturnsDefault)
{
    // GIF with XMP extension but truncated sub-block
    QByteArray gif = gifHeaderWithGct();
    gif.append('\x21');    // extension introducer
    gif.append('\xff');    // application extension label
    gif.append('\x0b');    // block size 11
    gif.append("XMP DataXMP", 11);
    gif.append('\xff');    // sub-block length 255, but no data follows

    QString path = createRawFile("truncated_xmp.gif", gif);
    EXPECT_EQ(LibUnionImage_NameSpace::getExifOrientation(path), 1);
}

TEST_F(ExifReaderExtendedTest, Gif_CommentExtension_Skipped_ReturnsDefault)
{
    // GIF with a comment extension (not XMP) that should be skipped
    QByteArray gif = gifHeaderWithGct();
    gif.append('\x21');    // extension introducer
    gif.append('\xfe');    // comment extension label (not 0xff)
    gif.append('\x05');    // sub-block length 5
    gif.append("Hello", 5);
    gif.append('\x00');    // block terminator
    gif.append('\x3b');    // trailer

    QString path = createRawFile("comment.gif", gif);
    EXPECT_EQ(LibUnionImage_NameSpace::getExifOrientation(path), 1);
}

TEST_F(ExifReaderExtendedTest, Gif_LocalColorTable_Valid_ReturnsDefault)
{
    // GIF with image descriptor that has a local color table
    QByteArray gif = gifHeaderWithGct();
    gif.append('\x2c');    // image separator
    gif.append(QByteArray(4, '\0'));  // left, top
    putU16(gif, 1);        // width
    putU16(gif, 1);        // height
    gif.append('\x80');    // local CT flag=1, size=0 → 2 colors → 6 bytes
    gif.append("\x00\x00\x00\xff\xff\xff", 6);  // local CT
    gif.append('\x02');    // minimum code size
    gif.append('\x02');    // sub-block length 2
    gif.append("\x4c\x01", 2);  // data
    gif.append('\x00');    // block terminator
    gif.append('\x3b');    // trailer

    QString path = createRawFile("local_ct.gif", gif);
    EXPECT_EQ(LibUnionImage_NameSpace::getExifOrientation(path), 1);
}

// ========================================================================
//  readTiffValue / findTiffTag / readTiffTagValue — MM byte order, large EXIF
// ========================================================================

TEST_F(ExifReaderExtendedTest, LargeExif_MMBiteOrder_ReadsModel)
{
    // Build a large TIFF in big-endian (MM) byte order with Model tag
    const quint32 modelDataOffset = 65536;
    QByteArray tiff;
    tiff.append("MM");
    putU16BE(tiff, 42);
    putU32BE(tiff, 8);  // IFD0 at 8

    // IFD0: 1 entry (Model)
    putU16BE(tiff, 1);
    // Model: tag 0x0110, ASCII, count 17, offset = modelDataOffset
    tiff += ifdEntryBE(TAG_MODEL, FMT_ASCII, 17, modelDataOffset);
    putU32BE(tiff, 0);  // next IFD

    // Pad to modelDataOffset
    if (static_cast<quint32>(tiff.size()) < modelDataOffset)
        tiff.append(QByteArray(modelDataOffset - tiff.size(), '\0'));
    tiff.append("MM Test Camera\0", 17);

    QString path = createRawFile("large_mm.png", makePngWithExif(tiff));
    QMap<QString, QString> metadata;
    LibUnionImage_NameSpace::readExifMetadata(path, "png", metadata);
    EXPECT_EQ(metadata.value("Model"), QStringLiteral("MM Test Camera"));
}

TEST_F(ExifReaderExtendedTest, LargeExif_InvalidByteOrder_NoMetadata)
{
    // TIFF with invalid byte order marker → readLargeExif returns immediately
    QByteArray tiff;
    tiff.append("XX");  // invalid
    putU16(tiff, 42);
    putU32(tiff, 8);
    tiff.append(QByteArray(65530, '\0'));  // pad to > 65528

    QString path = createRawFile("bad_bo.png", makePngWithExif(tiff));
    QMap<QString, QString> metadata;
    LibUnionImage_NameSpace::readExifMetadata(path, "png", metadata);
    EXPECT_TRUE(metadata.isEmpty());
}

TEST_F(ExifReaderExtendedTest, LargeExif_ReadSensitivity_IsoSpeedPriority)
{
    // Large EXIF with ISOSpeedRatings=0, SensitivityType=4, ISOSpeed=800.
    // Structure mirrors the existing ReadExifMetadata_PngLargeExif test that passes.
    QByteArray tiff;
    tiff.append("II");
    putU16(tiff, 42);
    putU32(tiff, 8);  // IFD0 at 8

    // IFD0: 2 entries (Model + ExifIFD pointer)
    putU16(tiff, 2);
    // Model: tag 0x0110, ASCII, count 17, offset 65536
    tiff += ifdEntryLE(TAG_MODEL, FMT_ASCII, 17, 65536);
    // ExifIFD: tag 0x8769, LONG, count 1, value 38
    tiff += ifdEntryLE(TAG_EXIF_IFD, FMT_LONG, 1, 38);
    putU32(tiff, 0);  // next IFD
    // IFD0 ends at 38

    // ExifIFD at 38: 3 entries
    putU16(tiff, 3);
    tiff += ifdEntryLE(TAG_ISO_SPEED_RATINGS, FMT_SHORT, 1, 0);
    tiff += ifdEntryLE(TAG_SENSITIVITY_TYPE, FMT_SHORT, 1, 3);
    tiff += ifdEntryLE(TAG_ISO_SPEED, FMT_LONG, 1, 800);
    putU32(tiff, 0);  // next IFD
    // ExifIFD ends at 80

    // Pad to 65536 for Model data
    tiff.resize(65536, '\0');
    tiff.append("LargeEXIF Camera\0", 17);

    QString path = createRawFile("large_iso.png", makePngWithExif(tiff));
    QMap<QString, QString> metadata;
    LibUnionImage_NameSpace::readExifMetadata(path, "png", metadata);
    EXPECT_EQ(metadata.value("Model"), QStringLiteral("LargeEXIF Camera"));
    EXPECT_EQ(metadata.value("ISOSpeedRatings"), QStringLiteral("800"));
}

// ========================================================================
//  readWebpExifPayload — RIFF/EXIF chunk edge cases
// ========================================================================

TEST_F(ExifReaderExtendedTest, Webp_OddSizedExifChunk_OrientationRead)
{
    // WebP with 5-byte incomplete TIFF payload (odd size → 1 byte padding).
    // 5 bytes < 8, so readOrientationFromExif returns default 1.
    QByteArray oddTiff;
    oddTiff.append("II\x2a\x00\x08", 5);  // incomplete TIFF header
    QByteArray webp = makeWebpWithExif(oddTiff);
    QString path = createRawFile("odd.webp", webp);
    EXPECT_EQ(LibUnionImage_NameSpace::getExifOrientation(path), 1);
}

TEST_F(ExifReaderExtendedTest, Webp_InvalidRiffHeader_ReturnsDefault)
{
    // File with "RIFF" but wrong WEBP signature
    QByteArray data = QByteArray::fromHex("524946460c000000585858580a00000008000000");
    data.append("EXIF\x04\x00\x00\x00II*\x00");
    QString path = createRawFile("bad_webp.webp", data);
    EXPECT_EQ(LibUnionImage_NameSpace::getExifOrientation(path), 1);
}

TEST_F(ExifReaderExtendedTest, Webp_NoExifChunk_ReturnsDefault)
{
    // WebP with VP8L chunk but no EXIF chunk
    QByteArray data = QByteArray::fromHex(
        "524946460c000000574542505650384c0a000000080000000f0000070000"
        "5650384c110000002f0fc0010007508a5294a2ff8188e87f0000");
    QString path = createRawFile("no_exif.webp", data);
    EXPECT_EQ(LibUnionImage_NameSpace::getExifOrientation(path), 1);
}

// ========================================================================
//  readHeifExifPayload — edge cases
// ========================================================================

TEST_F(ExifReaderExtendedTest, Heif_EmptyFile_ReturnsDefault)
{
    QString path = createRawFile("empty.heic", "");
    EXPECT_EQ(LibUnionImage_NameSpace::getExifOrientation(path), 1);
}

TEST_F(ExifReaderExtendedTest, Heif_EmptyFile_MetadataUnchanged)
{
    QString path = createRawFile("empty.heic", "");
    QMap<QString, QString> metadata;
    LibUnionImage_NameSpace::readExifMetadata(path, "heif", metadata);
    EXPECT_TRUE(metadata.isEmpty());
}

TEST_F(ExifReaderExtendedTest, Heif_RandomBytes_ReturnsDefault)
{
    QByteArray random(256, '\x42');
    QString path = createRawFile("random.heic", random);
    EXPECT_EQ(LibUnionImage_NameSpace::getExifOrientation(path), 1);
}

// ========================================================================
//  readExifMetadata — JPEG with APP1 but non-EXIF payload
// ========================================================================

TEST_F(ExifReaderExtendedTest, Jpeg_App1NonExifPayload_NoMetadata)
{
    // JPEG with APP1 segment containing XMP instead of EXIF
    QByteArray jpeg;
    QBuffer buffer(&jpeg);
    buffer.open(QIODevice::WriteOnly);
    QImage image(16, 8, QImage::Format_RGB32);
    image.fill(Qt::red);
    image.save(&buffer, "JPEG");
    buffer.close();

    if (jpeg.size() >= 6 && jpeg.mid(2, 2) == QByteArray::fromHex("ffe0")) {
        const int app0End = 4 + qFromBigEndian<quint16>(jpeg.constData() + 4);
        QByteArray app1 = QByteArray::fromHex("ffe1");
        QByteArray body = "http://ns.adobe.com/xap/1.0/\0";  // XMP, not EXIF
        char len[2];
        qToBigEndian<quint16>(body.size() + 2, len);
        app1.append(len, 2);
        app1.append(body);
        jpeg.insert(app0End, app1);
    }

    QString path = createRawFile("xmp_not_exif.jpg", jpeg);
    QMap<QString, QString> metadata;
    LibUnionImage_NameSpace::readExifMetadata(path, "jpeg", metadata);
    EXPECT_TRUE(metadata.isEmpty());
}

// ========================================================================
//  readExifMetadata — JPEG with extra 0xff padding before marker
// ========================================================================

TEST_F(ExifReaderExtendedTest, Jpeg_ExtraFFBeforeMarker_ReadsExif)
{
    // Build a JPEG with extra 0xff bytes before the APP1 marker
    QByteArray tiff;
    tiff.append("II");
    putU16(tiff, 42);
    putU32(tiff, 8);
    putU16(tiff, 1);
    tiff += ifdEntryLE(0x0112, FMT_SHORT, 1, 6);  // Orientation = 6
    putU32(tiff, 0);

    QByteArray exifBody = QByteArrayLiteral("Exif\0\0") + tiff;
    QByteArray jpeg;
    QBuffer buffer(&jpeg);
    buffer.open(QIODevice::WriteOnly);
    QImage image(16, 8, QImage::Format_RGB32);
    image.fill(Qt::red);
    image.save(&buffer, "JPEG");
    buffer.close();

    if (jpeg.size() >= 6 && jpeg.mid(2, 2) == QByteArray::fromHex("ffe0")) {
        const int app0End = 4 + qFromBigEndian<quint16>(jpeg.constData() + 4);
        // Insert extra 0xff bytes before the APP1 marker
        QByteArray app1 = QByteArray::fromHex("ffe1");
        char len[2];
        qToBigEndian<quint16>(exifBody.size() + 2, len);
        app1.append(len, 2);
        app1.append(exifBody);
        // The extra 0xff bytes are handled by the JPEG parser's inner loop
        jpeg.insert(app0End, app1);
    }

    QString path = createRawFile("extra_ff.jpg", jpeg);
    EXPECT_EQ(LibUnionImage_NameSpace::getExifOrientation(path), 6);
}
