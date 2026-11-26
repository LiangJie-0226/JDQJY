#include <QtTest>
#include <QTemporaryDir>
#include <atomic>
#include <memory>
#include <QtEndian>
#include "CsvRecorder.h"
#include "BinRecorder.h"
#include "SafeApplication.h"
class ThrowingObject : public QObject {
public:
 bool event(QEvent*) override { throw std::runtime_error("injected event failure"); }
};
class Resilience : public QObject {
 Q_OBJECT
private slots:
 void twoMinuteStreamRotatesWithoutLosingSamples() {
  QTemporaryDir dir(QCoreApplication::applicationDirPath()+"/stream-XXXXXX");QVERIFY(dir.isValid());
  constexpr int rate=1000,channels=32,total=120000,blockSize=257;
  std::atomic<int> errors{0};
  {
   CsvRecorder csv(dir.path(),rate,channels);BinRecorder bin(dir.path(),rate,channels);
   csv.onFileClosed=[](const QString&,long long){};csv.onError=bin.onError=[&](const QString&){++errors;};
   for(int first=0;first<total;first+=blockSize) {
    const int rows=std::min(blockSize,total-first);std::vector<double> block(rows*channels);
    for(int row=0;row<rows;++row) for(int ch=0;ch<channels;++ch) block[row*channels+ch]=(first+row)*.001+ch;
    csv.enqueue(block.data(),rows,first);bin.enqueue(block.data(),rows,first);
   }
  }
  QCOMPARE(errors.load(),0);
  const auto csvNames=QDir(dir.path()).entryList({"*.csv"},QDir::Files,QDir::Name);
  const auto binNames=QDir(dir.path()).entryList({"*.dat"},QDir::Files,QDir::Name);
  QCOMPARE(csvNames.size(),24);QCOMPARE(binNames.size(),24);int expectedIndex=0;
  for(const auto& name:csvNames) {
   QFile file(QDir(dir.path()).filePath(name));QVERIFY(file.open(QIODevice::ReadOnly));QVERIFY(file.readLine().contains("AI31"));int rows=0;
   while(!file.atEnd()) {
    const auto fields=file.readLine().trimmed().split(',');QCOMPARE(fields.size(),34);QCOMPARE(fields[0].toInt(),expectedIndex);
    QVERIFY(std::abs(fields[1].toDouble()-expectedIndex*.001)<1e-9);
    QVERIFY(std::abs(fields[2].toDouble()-expectedIndex*.001)<1e-9);QVERIFY(std::abs(fields[33].toDouble()-(expectedIndex*.001+31))<1e-9);
    ++expectedIndex;++rows;
   }
   QCOMPARE(rows,5000);
  }
  QCOMPARE(expectedIndex,total);
  for(int part=0;part<binNames.size();++part) {
   QFile file(QDir(dir.path()).filePath(binNames[part]));QVERIFY(file.open(QIODevice::ReadOnly));const auto header=file.read(28);
   QCOMPARE(header.size(),28);QCOMPARE(header.left(8),QByteArray(BinRecorder::kMagic,8));
   QCOMPARE(qFromLittleEndian<quint32>(header.constData()+8),quint32(channels));
   QCOMPARE(qFromLittleEndian<qint64>(header.constData()+20),qint64(part*5000));
   QByteArray expected(5000*channels*4,Qt::Uninitialized);
   for(int row=0;row<5000;++row) for(int ch=0;ch<channels;++ch) {
    const float value=float((part*5000+row)*.001+ch);std::memcpy(expected.data()+(row*channels+ch)*4,&value,4);
   }
   QVERIFY2(file.readAll()==expected,"Binary samples must preserve exact float32 order across file boundaries");
  }
 }
 void binaryRotationHeaderMatchesFirstStoredSample() {
  QTemporaryDir dir(QCoreApplication::applicationDirPath()+"/binary-rotation-XXXXXX");QVERIFY(dir.isValid());
  std::vector<double> values(503,1.0);
  {BinRecorder recorder(dir.path(),100.1,1);recorder.enqueue(values.data(),503,0);}
  const auto names=QDir(dir.path()).entryList({"*.dat"},QDir::Files,QDir::Name);QCOMPARE(names.size(),2);
  QFile file(QDir(dir.path()).filePath(names[1]));QVERIFY(file.open(QIODevice::ReadOnly));const auto header=file.read(28);QCOMPARE(header.size(),28);
  QCOMPARE(qFromLittleEndian<qint64>(header.constData()+20),qint64(501));
 }
 void concurrentBinarySessionsKeepSeparateFiles() {
  QTemporaryDir dir(QCoreApplication::applicationDirPath()+"/binary-sessions-XXXXXX");QVERIFY(dir.isValid());
  std::vector<std::unique_ptr<BinRecorder>> writers;
  for(int i=0;i<40;++i) writers.push_back(std::make_unique<BinRecorder>(dir.path(),100,1));
  double value=1;for(auto& writer:writers) writer->enqueue(&value,1,0);
  writers.clear();QCOMPARE(QDir(dir.path()).entryList({"*.dat"},QDir::Files).size(),40);
 }
 void concurrentRecordingSessionsKeepSeparateFiles() {
  QTemporaryDir dir(QCoreApplication::applicationDirPath()+"/sessions-XXXXXX");QVERIFY(dir.isValid());
  std::vector<std::unique_ptr<CsvRecorder>> writers;
  for(int i=0;i<40;++i) { auto writer=std::make_unique<CsvRecorder>(dir.path(),100,1);writer->onFileClosed=[](const QString&,long long){};writers.push_back(std::move(writer)); }
  double value=1;for(auto& writer:writers) writer->enqueue(&value,1,0);
  writers.clear();QCOMPARE(QDir(dir.path()).entryList({"*.csv"},QDir::Files).size(),40);
 }
 void eventExceptionIsContained() {
  auto app=static_cast<SafeApplication*>(qApp); QString message;
  app->onUnexpectedError=[&](const QString& value){message=value;};
  ThrowingObject object; QEvent event(QEvent::User);
  QVERIFY(!app->notify(&object,&event)); QVERIFY(message.contains("injected"));
  app->onUnexpectedError={};
  QObject normal; QVERIFY(app->notify(&normal,&event));
 }
 void invalidRecorderFormat() {
  QVERIFY_THROWS_EXCEPTION(std::invalid_argument,CsvRecorder(".",0,1));
  QVERIFY_THROWS_EXCEPTION(std::invalid_argument,BinRecorder(".",100,0));
 }
 void writerExceptionsAreContained() {
  QTemporaryDir dir(QCoreApplication::applicationDirPath()+"/writer-XXXXXX"); QVERIFY(dir.isValid());
  std::atomic<int> errors{0}; double block[2]={1,2};
  {
   CsvRecorder csv(dir.path(),100,1);
   csv.onError=[&](const QString&){++errors;};
   csv.onFileOpened=[](const QString&){throw 42;};
   csv.enqueue(block,2,0); csv.completeAndWait(); csv.completeAndWait();
  }
  {
   BinRecorder bin(dir.path(),100,1);
   bin.onError=[&](const QString&){++errors;};
   bin.onFileClosed=[](const QString&,long long){throw std::runtime_error("close callback");};
   bin.enqueue(block,2,0); bin.completeAndWait(); bin.completeAndWait();
  }
  QCOMPARE(errors.load(),2);
 }
 void drainsBeforeDestruction() {
  QTemporaryDir dir(QCoreApplication::applicationDirPath()+"/drain-XXXXXX"); QVERIFY(dir.isValid());
  double block[3]={1,2,3}; long long rows=0;
  { CsvRecorder csv(dir.path(),100,1); csv.onFileClosed=[&](const QString&,long long count){rows=count;}; csv.enqueue(block,3,0); }
  QCOMPARE(rows,3LL);
 }
};
int main(int argc,char**argv) { SafeApplication app(argc,argv); Resilience test; return QTest::qExec(&test,argc,argv); }
#include "tst_resilience.moc"
