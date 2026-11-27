#include <gtest/gtest.h>

#include <QByteArray>
#include <QTemporaryFile>
#include <QtDebug>
#include <QtEndian>

#include "track/steminfo.h"
#include "track/steminfoimporter.h"

namespace {

TEST(StemInfoTest, equality) {
    StemInfo stem1("Foo", "black"), stem2("Bar", "white");

    ASSERT_NE(stem1, stem2);
    stem1.setColor(stem2.getColor());
    ASSERT_NE(stem1, stem2);
    stem1.setLabel(stem2.getLabel());
    ASSERT_EQ(stem1, stem2);
    stem1.setColor(QColor(0xff, 0xff, 0xff)); // #fd4a4a
    ASSERT_EQ(stem1, stem2);
}

TEST(StemInfoTest, validity) {
    StemInfo stem("black", "foo");

    ASSERT_FALSE(stem.isValid());
    stem.setColor("red");
    ASSERT_TRUE(stem.isValid());
    stem.setLabel("");
    ASSERT_FALSE(stem.isValid());
    stem.setLabel("Foo");
    ASSERT_TRUE(stem.isValid());

    stem = StemInfo("Bar", "green");
    ASSERT_TRUE(stem.isValid());
}

/// A minimal MP4 with only moov/udta/stem holding the given manifest
QByteArray mp4WithManifest(const QByteArray& manifest) {
    const auto box = [](const char* type, const QByteArray& content) {
        QByteArray out;
        char size[4];
        qToBigEndian<quint32>(static_cast<quint32>(8 + content.size()), size);
        out.append(size, 4);
        out.append(type, 4);
        out.append(content);
        return out;
    };
    return box("moov", box("udta", box("stem", manifest)));
}

class StemManifestFile {
  public:
    explicit StemManifestFile(const QByteArray& manifest) {
        EXPECT_TRUE(m_file.open());
        m_file.write(mp4WithManifest(manifest));
        m_file.flush();
    }
    QString path() const {
        return m_file.fileName();
    }

  private:
    QTemporaryFile m_file;
};

const QByteArray kStems = R"("version":1,"stems":[{"name":"Drums","color":"#009E73"},)"
                          R"({"name":"Bass","color":"#D55E00"},{"name":"Vocals","color":"#56B4E9"}])";

TEST(StemInfoImporterTest, gainDbIsReadFromTheUboriosKey) {
    StemManifestFile file("{" + kStems + R"(,"uboros":{"gain_db":-3.7}})");
    EXPECT_DOUBLE_EQ(-3.7, mixxx::StemInfoImporter::importGainDb(file.path()));
    // The extra key does not disturb the stems
    const QList<StemInfo> stems = mixxx::StemInfoImporter::importStemInfos(file.path());
    ASSERT_EQ(3, stems.size());
    EXPECT_EQ("Drums", stems[0].getLabel());
    EXPECT_EQ("Vocals", stems[2].getLabel());
}

TEST(StemInfoImporterTest, gainDbIsZeroWithoutTheKey) {
    StemManifestFile file("{" + kStems + "}");
    EXPECT_EQ(0.0, mixxx::StemInfoImporter::importGainDb(file.path()));
    EXPECT_EQ(3, mixxx::StemInfoImporter::importStemInfos(file.path()).size());
}

TEST(StemInfoImporterTest, gainDbIgnoresValuesOutOfRange) {
    for (const char* value : {"3.0", "-30", "\"loud\"", "null", "[]"}) {
        StemManifestFile file("{" + kStems + R"(,"uboros":{"gain_db":)" + value + "}}");
        EXPECT_EQ(0.0, mixxx::StemInfoImporter::importGainDb(file.path())) << value;
    }
    StemManifestFile noObject("{" + kStems + R"(,"uboros":5})");
    EXPECT_EQ(0.0, mixxx::StemInfoImporter::importGainDb(noObject.path()));
    // Edge of the accepted range
    StemManifestFile edge("{" + kStems + R"(,"uboros":{"gain_db":-24}})");
    EXPECT_EQ(-24.0, mixxx::StemInfoImporter::importGainDb(edge.path()));
}

TEST(StemInfoImporterTest, gainDbIsZeroForFilesWithoutManifest) {
    EXPECT_EQ(0.0, mixxx::StemInfoImporter::importGainDb(QStringLiteral("/nonexistent/file.mp4")));
    QTemporaryFile garbage;
    ASSERT_TRUE(garbage.open());
    garbage.write("not an mp4 at all, not even close");
    garbage.flush();
    EXPECT_EQ(0.0, mixxx::StemInfoImporter::importGainDb(garbage.fileName()));
}

} // namespace
