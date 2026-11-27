#include "stems/stemfile.h"

#include <FLAC/metadata.h>
#include <FLAC/stream_decoder.h>
#include <FLAC/stream_encoder.h>

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QStandardPaths>
#include <QStorageInfo>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace mixxx {
namespace stems {

const QString kStemFileSuffix = QStringLiteral(".mxflac");
const QString kStemStoreDir = QStringLiteral("MIXXX/STEMS");

namespace {

constexpr int kMaxRootSearchDepth = 12;
constexpr int kProbes = 8;
constexpr qint64 kProbeFrames = 4096;
constexpr qint64 kEncodeBlock = 16384;
// Room for rewriting the comments in place (updateStemFileStamp)
constexpr unsigned kPaddingBytes = 4096;

const char* const kFormatTag = "UBOROS_STEMS";
const char* const kLayoutTag = "UBOROS_LAYOUT";
const char* const kScaleTag = "UBOROS_SCALE";
const char* const kPathTag = "UBOROS_PATH";
const char* const kSizeTag = "UBOROS_SIZE";
const char* const kMTimeTag = "UBOROS_MTIME";
const char* const kFramesTag = "UBOROS_FRAMES";
const char* const kProbeTag = "UBOROS_PROBE";
const char* const kLevelTag = "UBOROS_LEVEL";
const char* const kLayout = "drums,vocals; bass+melody = track - drums - vocals";

bool addComment(FLAC__StreamMetadata* pTags, const char* name, const QString& value) {
    FLAC__StreamMetadata_VorbisComment_Entry entry;
    if (!FLAC__metadata_object_vorbiscomment_entry_from_name_value_pair(
                &entry, name, value.toUtf8().constData())) {
        return false;
    }
    // copy = false: the block takes the entry
    return FLAC__metadata_object_vorbiscomment_append_comment(pTags, entry, false);
}

bool replaceComment(FLAC__StreamMetadata* pTags, const char* name, const QString& value) {
    FLAC__StreamMetadata_VorbisComment_Entry entry;
    if (!FLAC__metadata_object_vorbiscomment_entry_from_name_value_pair(
                &entry, name, value.toUtf8().constData())) {
        return false;
    }
    return FLAC__metadata_object_vorbiscomment_replace_comment(pTags, entry, true, false);
}

struct DecodeState {
    const std::function<bool(qint64, qint64, const int16_t*)>* pSink = nullptr;
    qint64 position = 0;
    std::vector<int16_t> buffer;
    bool error = false;
    bool stopped = false;
};

FLAC__StreamDecoderWriteStatus decodeWrite(const FLAC__StreamDecoder*,
        const FLAC__Frame* pFrame,
        const FLAC__int32* const pBuffers[],
        void* pClient) {
    auto* pState = static_cast<DecodeState*>(pClient);
    if (pState->error || pFrame->header.channels != kStemFileChannels ||
            pFrame->header.bits_per_sample != 16) {
        pState->error = true;
        return FLAC__STREAM_DECODER_WRITE_STATUS_ABORT;
    }
    // libFLAC gives the first sample of every frame: a frame lost to a
    // damaged sector does not shift the following ones (the error stops the
    // decoding anyway)
    if (pFrame->header.number_type == FLAC__FRAME_NUMBER_TYPE_SAMPLE_NUMBER) {
        pState->position = static_cast<qint64>(pFrame->header.number.sample_number);
    }
    const unsigned count = pFrame->header.blocksize;
    pState->buffer.resize(size_t(count) * kStemFileChannels);
    int16_t* pOut = pState->buffer.data();
    for (unsigned i = 0; i < count; ++i) {
        for (int c = 0; c < kStemFileChannels; ++c) {
            *pOut++ = static_cast<int16_t>(pBuffers[c][i]);
        }
    }
    if (!(*pState->pSink)(pState->position, count, pState->buffer.data())) {
        pState->stopped = true;
        return FLAC__STREAM_DECODER_WRITE_STATUS_ABORT;
    }
    pState->position += count;
    return FLAC__STREAM_DECODER_WRITE_STATUS_CONTINUE;
}

void decodeError(const FLAC__StreamDecoder*, FLAC__StreamDecoderErrorStatus, void* pClient) {
    // A damaged frame (FAT drive pulled out while writing...): the stems are
    // not used rather than played with a hole
    static_cast<DecodeState*>(pClient)->error = true;
}

} // namespace

QString stemFileName(const QString& relPath) {
    return QString::fromLatin1(QCryptographicHash::hash(
                                       relPath.toUtf8(), QCryptographicHash::Sha1)
                                       .toHex()
                                       .left(24)) +
            kStemFileSuffix;
}

QString stemStoreRoot(const QString& trackLocation) {
    const QFileInfo trackInfo(trackLocation);
    QDir dir = trackInfo.absoluteDir();
    for (int depth = 0; depth < kMaxRootSearchDepth; ++depth) {
        // MIXXX/STEMS or MIXXX/ANLZ, not just MIXXX: Android's shared storage
        // is case-insensitive and may have a "Mixxx" folder of its own
        if (QFileInfo(dir.filePath(kStemStoreDir)).isDir() ||
                QFileInfo(dir.filePath(QStringLiteral("MIXXX/ANLZ"))).isDir() ||
                QFileInfo(dir.filePath(QStringLiteral("PIONEER"))).isDir()) {
            return dir.absolutePath();
        }
        if (!dir.cdUp()) {
            break;
        }
    }
    const QString path = trackInfo.absoluteFilePath();
    const QStringList parts = path.split(QChar('/'), Qt::SkipEmptyParts);
    if (parts.size() >= 3 && parts[0] == QStringLiteral("storage")) {
        if (parts[1] == QStringLiteral("self")) {
            return QString();
        }
        if (parts[1] == QStringLiteral("emulated")) {
            return parts.size() >= 4
                    ? QStringLiteral("/storage/emulated/") + parts[2]
                    : QString();
        }
        return QStringLiteral("/storage/") + parts[1];
    }
    const QString root = QStorageInfo(trackInfo.absolutePath()).rootPath();
    if (root.isEmpty() || root == QStringLiteral("/")) {
        return QString();
    }
    return root;
}

QString appStemStoreDir() {
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) +
            QStringLiteral("/stems");
}

QList<StemFileLocation> stemFileLocations(const QString& trackLocation) {
    QList<StemFileLocation> locations;
    const QString absolute = QFileInfo(trackLocation).absoluteFilePath();
    const QString root = stemStoreRoot(absolute);
    if (!root.isEmpty()) {
        const QString relPath = QDir(root).relativeFilePath(absolute);
        locations.append({root,
                relPath,
                root + QChar('/') + kStemStoreDir + QChar('/') + stemFileName(relPath)});
    }
    locations.append({QString(),
            absolute,
            appStemStoreDir() + QChar('/') + stemFileName(absolute)});
    return locations;
}

QByteArray computeProbe(qint64 frames,
        const std::function<bool(qint64, qint64, float*)>& read) {
    if (frames < kProbeFrames * (kProbes + 1)) {
        return QByteArray();
    }
    QCryptographicHash hash(QCryptographicHash::Sha1);
    hash.addData(QByteArray::number(frames));
    std::vector<float> buffer(size_t(kProbeFrames) * 2);
    std::vector<int16_t> rounded(buffer.size());
    for (int k = 0; k < kProbes; ++k) {
        const qint64 start = frames * (k + 1) / (kProbes + 1) - kProbeFrames / 2;
        std::fill(buffer.begin(), buffer.end(), 0.0f);
        if (!read(start, kProbeFrames, buffer.data())) {
            return QByteArray();
        }
        for (size_t i = 0; i < buffer.size(); ++i) {
            const long value = std::lrint(buffer[i] * 32767.0f);
            rounded[i] = static_cast<int16_t>(std::clamp(value, -32768L, 32767L));
        }
        hash.addData(QByteArrayView(reinterpret_cast<const char*>(rounded.data()),
                qsizetype(rounded.size() * sizeof(int16_t))));
    }
    return hash.result().toHex();
}

bool writeStemFile(const QString& path,
        const StemFileInfo& info,
        const std::function<void(qint64, qint64, int16_t*)>& fetch,
        const std::atomic<bool>* pCancel) {
    if (info.frames <= 0 || info.sampleRate <= 0 ||
            !QDir().mkpath(QFileInfo(path).absolutePath())) {
        return false;
    }
    const QString tempPath = path + QStringLiteral(".part");
    QFile::remove(tempPath);
    FLAC__StreamEncoder* pEncoder = FLAC__stream_encoder_new();
    FLAC__StreamMetadata* pTags = FLAC__metadata_object_new(FLAC__METADATA_TYPE_VORBIS_COMMENT);
    FLAC__StreamMetadata* pPadding = FLAC__metadata_object_new(FLAC__METADATA_TYPE_PADDING);
    if (!pEncoder || !pTags || !pPadding) {
        if (pEncoder) {
            FLAC__stream_encoder_delete(pEncoder);
        }
        if (pTags) {
            FLAC__metadata_object_delete(pTags);
        }
        if (pPadding) {
            FLAC__metadata_object_delete(pPadding);
        }
        return false;
    }
    pPadding->length = kPaddingBytes;
    bool ok = addComment(pTags, kFormatTag, QString::number(kStemFileFormat)) &&
            addComment(pTags, kLayoutTag, QString::fromLatin1(kLayout)) &&
            addComment(pTags, kScaleTag, QString::number(kStemFileScale)) &&
            addComment(pTags, kPathTag, info.relPath) &&
            addComment(pTags, kSizeTag, QString::number(info.fileSize)) &&
            addComment(pTags, kMTimeTag, QString::number(info.fileMTime)) &&
            addComment(pTags, kFramesTag, QString::number(info.frames)) &&
            addComment(pTags, kProbeTag, QString::fromLatin1(info.probe)) &&
            addComment(pTags, kLevelTag, QString::number(info.level));
    FLAC__StreamMetadata* blocks[2] = {pTags, pPadding};
    ok = ok && FLAC__stream_encoder_set_channels(pEncoder, kStemFileChannels) &&
            FLAC__stream_encoder_set_bits_per_sample(pEncoder, 16) &&
            FLAC__stream_encoder_set_sample_rate(pEncoder, static_cast<unsigned>(info.sampleRate)) &&
            FLAC__stream_encoder_set_compression_level(pEncoder, 5) &&
            FLAC__stream_encoder_set_total_samples_estimate(
                    pEncoder, static_cast<FLAC__uint64>(info.frames)) &&
            FLAC__stream_encoder_set_metadata(pEncoder, blocks, 2);
    const bool initialized = ok &&
            FLAC__stream_encoder_init_file(pEncoder,
                    QFile::encodeName(tempPath).constData(),
                    nullptr,
                    nullptr) == FLAC__STREAM_ENCODER_INIT_STATUS_OK;
    ok = initialized;
    if (initialized) {
        std::vector<int16_t> in(size_t(kEncodeBlock) * kStemFileChannels);
        std::vector<FLAC__int32> pcm(in.size());
        for (qint64 position = 0; ok && position < info.frames; position += kEncodeBlock) {
            if (pCancel && pCancel->load(std::memory_order_relaxed)) {
                ok = false;
                break;
            }
            const qint64 count = std::min(kEncodeBlock, info.frames - position);
            fetch(position, count, in.data());
            const size_t samples = size_t(count) * kStemFileChannels;
            std::copy(in.begin(), in.begin() + samples, pcm.begin());
            ok = FLAC__stream_encoder_process_interleaved(
                    pEncoder, pcm.data(), static_cast<unsigned>(count));
        }
        // Also closes the file after a failure
        ok = FLAC__stream_encoder_finish(pEncoder) && ok;
    }
    FLAC__stream_encoder_delete(pEncoder);
    FLAC__metadata_object_delete(pTags);
    FLAC__metadata_object_delete(pPadding);
    if (!ok) {
        QFile::remove(tempPath);
        return false;
    }
    // Replaces the file in one step: the stems kept before are never lost
    if (::rename(QFile::encodeName(tempPath).constData(), QFile::encodeName(path).constData()) != 0) {
        QFile::remove(tempPath);
        return false;
    }
    return true;
}

bool readStemFileInfo(const QString& path, StemFileInfo* pInfo) {
    const QByteArray encodedPath = QFile::encodeName(path);
    FLAC__StreamMetadata streamInfo;
    if (!FLAC__metadata_get_streaminfo(encodedPath.constData(), &streamInfo)) {
        return false;
    }
    if (streamInfo.data.stream_info.channels != kStemFileChannels ||
            streamInfo.data.stream_info.bits_per_sample != 16 ||
            streamInfo.data.stream_info.total_samples == 0) {
        return false;
    }
    FLAC__StreamMetadata* pTags = nullptr;
    if (!FLAC__metadata_get_tags(encodedPath.constData(), &pTags) || !pTags) {
        return false;
    }
    QHash<QString, QString> values;
    const auto& comments = pTags->data.vorbis_comment;
    for (FLAC__uint32 i = 0; i < comments.num_comments; ++i) {
        char* pName = nullptr;
        char* pValue = nullptr;
        if (FLAC__metadata_object_vorbiscomment_entry_to_name_value_pair(
                    comments.comments[i], &pName, &pValue)) {
            values.insert(QString::fromUtf8(pName).toUpper(), QString::fromUtf8(pValue));
            std::free(pName);
            std::free(pValue);
        }
    }
    FLAC__metadata_object_delete(pTags);
    StemFileInfo info;
    info.format = values.value(QString::fromLatin1(kFormatTag)).toInt();
    if (info.format != kStemFileFormat) {
        return false;
    }
    info.relPath = values.value(QString::fromLatin1(kPathTag));
    info.fileSize = values.value(QString::fromLatin1(kSizeTag)).toLongLong();
    info.fileMTime = values.value(QString::fromLatin1(kMTimeTag)).toLongLong();
    info.frames = static_cast<qint64>(streamInfo.data.stream_info.total_samples);
    info.sampleRate = static_cast<int>(streamInfo.data.stream_info.sample_rate);
    info.probe = values.value(QString::fromLatin1(kProbeTag)).toLatin1();
    info.level = values.value(QString::fromLatin1(kLevelTag)).toInt();
    if (info.relPath.isEmpty() || info.probe.isEmpty() ||
            values.value(QString::fromLatin1(kFramesTag)).toLongLong() != info.frames) {
        return false;
    }
    *pInfo = info;
    return true;
}

bool decodeStemFile(const QString& path,
        const std::function<bool(qint64, qint64, const int16_t*)>& sink) {
    FLAC__StreamDecoder* pDecoder = FLAC__stream_decoder_new();
    if (!pDecoder) {
        return false;
    }
    DecodeState state;
    state.pSink = &sink;
    bool ok = FLAC__stream_decoder_init_file(pDecoder,
                      QFile::encodeName(path).constData(),
                      decodeWrite,
                      nullptr,
                      decodeError,
                      &state) == FLAC__STREAM_DECODER_INIT_STATUS_OK;
    if (ok) {
        ok = FLAC__stream_decoder_process_until_end_of_stream(pDecoder);
        FLAC__stream_decoder_finish(pDecoder);
    }
    FLAC__stream_decoder_delete(pDecoder);
    return ok && !state.error && !state.stopped;
}

bool updateStemFileStamp(const QString& path, qint64 fileSize, qint64 fileMTime) {
    FLAC__Metadata_Chain* pChain = FLAC__metadata_chain_new();
    if (!pChain) {
        return false;
    }
    bool ok = false;
    if (FLAC__metadata_chain_read(pChain, QFile::encodeName(path).constData())) {
        FLAC__Metadata_Iterator* pIterator = FLAC__metadata_iterator_new();
        if (pIterator) {
            FLAC__metadata_iterator_init(pIterator, pChain);
            do {
                FLAC__StreamMetadata* pBlock = FLAC__metadata_iterator_get_block(pIterator);
                if (pBlock->type == FLAC__METADATA_TYPE_VORBIS_COMMENT) {
                    ok = replaceComment(pBlock, kSizeTag, QString::number(fileSize)) &&
                            replaceComment(pBlock, kMTimeTag, QString::number(fileMTime));
                    break;
                }
            } while (FLAC__metadata_iterator_next(pIterator));
            FLAC__metadata_iterator_delete(pIterator);
        }
        // The padding left by writeStemFile(): only the first blocks change
        ok = ok && FLAC__metadata_chain_write(pChain, true, false);
    }
    FLAC__metadata_chain_delete(pChain);
    return ok;
}

} // namespace stems
} // namespace mixxx
