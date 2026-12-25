#include "FOSD-Classic-QWidgets/application/WorkbenchPresenter.h"
#include "FOSD-Classic-QWidgets/application/ClassicWorkbench.h"
#include "FOSD-Classic-QWidgets/features/visualization/presenters/VisualizationPresenter.h"
#include "FOSD-Classic-QWidgets/features/visualization/presenters/ModelPanelPresenter.h"
#include "FOSD-Classic-QWidgets/controls/renderhostwidget.h"
#include <QAction>
#include <QStatusBar>
#include <QVTKOpenGLNativeWidget.h>
#include <QSurfaceFormat>
#include <QtTest>
#include "FOSD-Classic-QWidgets/model/WorkbenchModel.h"
#include <QFile>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QTemporaryDir>
#include <QUdpSocket>
#include <QPushButton>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QPlainTextEdit>
#include <QLineEdit>
#include <QTextDocument>
#include <QTabWidget>
#include <QCheckBox>
#include <QRadioButton>
#include <QLabel>
#include <QLocale>
#include <QFrame>
#include <QWheelEvent>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTextBlock>
#include <QColorDialog>
#include <QStandardItemModel>
#include "FOSD-Classic-QWidgets/controls/qcustomplot/qcustomplot.h"
#include "FOSD-Classic-QWidgets/controls/switchcontrol.h"
#include <QSignalSpy>
#include <QSlider>
#include "../../../test/ParameterTestIsolation.h"
#include <QLayout>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QWindow>
#include <QDockWidget>
#include <QStackedWidget>
#include <QTableWidget>
#include <QtEndian>
#include <cmath>
#include <cstring>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <windowsx.h>
#endif
#include <vtkAutoInit.h>
#include <vtkCallbackCommand.h>
#include <vtkCommand.h>
#include <vtkNew.h>
VTK_MODULE_INIT(vtkRenderingOpenGL2);
VTK_MODULE_INIT(vtkRenderingFreeType);
VTK_MODULE_INIT(vtkInteractionStyle);
class TestWindow : public ClassicWorkbench {
public:
 QString selectedFile;
 fosd::ui::classic::WorkbenchPresenter &presenter(){return *findChild<fosd::ui::classic::WorkbenchPresenter *>();}
 QString chooseFile(bool,const QString &,const QString &) override { return selectedFile; }
};
static QByteArray jcs(float delta) {
 QByteArray bytes(24,'\0'); bytes.replace(0,4,QByteArray::fromHex("fafbfafb")); bytes[4]=6; bytes[19]=6; bytes[20]=12;
 for(int i=0;i<12;++i) { float value=1550.0f+i*.5f+delta; quint32 bits; std::memcpy(&bits,&value,4); char b[4]; qToLittleEndian(bits,reinterpret_cast<uchar *>(b)); bytes.append(b,4); }
 return bytes;
}
class WorkbenchMainTests:public QObject {
    Q_OBJECT

private slots:
#ifdef Q_OS_WIN
 void bundledModels() {
    using namespace fosd;
    using Method = Calculation::ReconstructionMethod;
    if (qEnvironmentVariableIsEmpty("FOSD_BUNDLE_ROOT"))
        QSKIP("Set FOSD_BUNDLE_ROOT to an extracted release directory");
    ParameterTestIsolation settings;
    settings.reset();
    ClassicWorkbench w;
    w.show();
    w.selectPage(1);
    QVERIFY(QTest::qWaitForWindowExposed(&w));
    auto &model = w.model();
    const QDir root(qEnvironmentVariable("FOSD_BUNDLE_ROOT"));
    for (const auto method : {Method::HyyIfe, Method::Wing3FbgIfe, Method::ImuBSpline,
                              Method::ImuBSplineSurface, Method::YzxFiveIfe}) {
        const bool imu = Calculation::isImuMethod(method);
        const auto name = imu ? "imu_flat_reference_800x400mm.stl"
                          : method == Method::YzxFiveIfe ? "YZX5.stl" : "LeftWing2_new.stl";
        const auto old = qgetenv("FOSD_MODEL_ROOT");
        qputenv("FOSD_MODEL_ROOT",root.absolutePath().toUtf8());
        const bool selected = model.setReconstructionMethod(method);
        if (old.isNull()) qunsetenv("FOSD_MODEL_ROOT"); else qputenv("FOSD_MODEL_ROOT",old);
        QVERIFY(selected);
        QTRY_VERIFY(model.state().hasModel && !model.state().modelPending);
        QCOMPARE(QFileInfo(model.loadedModelPath()), QFileInfo(root.filePath(QString("data/Model/")+name)));
        QVERIFY(model.originalModel() && model.originalModel()->size() > 0);
        qInfo() << name << model.originalModel()->size() << "nodes";
        if (imu) QVERIFY(model.state().imuModelSupported);
    }
    QVERIFY(model.state().yzxProfileLoaded && !model.state().fbgConfigured);
    QVERIFY(!model.state().yzxHasFileReference);
 }
 void yzxUdpLoopback() {
    using namespace fosd;
    using ui::classic::PanelId;
    const QDir root(qEnvironmentVariable("YZX_UDP_ROOT"));
    if (!qEnvironmentVariableIsSet("YZX_UDP_ROOT"))
        QSKIP("Set YZX_UDP_ROOT to the checkout containing tools/yzx and data/Model");
    QFile file(root.filePath("data/Model/YZX5.replay.json"));
    QVERIFY(file.open(QIODevice::ReadOnly));
    const auto scans=QJsonDocument::fromJson(file.readAll()).array();
    QCOMPARE(scans.size(),417);
    QFile profile(root.filePath("data/Model/YZX5.json"));
    QVERIFY(profile.open(QIODevice::ReadOnly));
    const auto zero=QJsonDocument::fromJson(profile.readAll()).object()["referenceNm"].toArray();
    QCOMPARE(zero.size(),30);

    ParameterTestIsolation settings;
    settings.reset();
    ClassicWorkbench w;
    w.resize(1440,900);
    w.show();
    QVERIFY(QTest::qWaitForWindowExposed(&w));
    auto &model=w.model();
    const auto old=qgetenv("FOSD_MODEL_ROOT");
    const bool bundle = !qEnvironmentVariableIsEmpty("FOSD_BUNDLE_ROOT");
    qputenv("FOSD_MODEL_ROOT",bundle ? qgetenv("FOSD_BUNDLE_ROOT") : root.absolutePath().toUtf8());
    const bool selected=model.setReconstructionMethod(Calculation::ReconstructionMethod::YzxFiveIfe);
    if (old.isNull()) qunsetenv("FOSD_MODEL_ROOT"); else qputenv("FOSD_MODEL_ROOT",old);
    QVERIFY(selected);
    QTRY_VERIFY(model.state().hasModel && model.state().yzxProfileLoaded && !model.state().modelPending);
    QCOMPARE(model.state().fbgConfigured, !bundle);
    QCOMPARE(model.wavelengthSource(),protocol::WavelengthSource::Network);

    QUdpSocket reserve;
    QVERIFY(reserve.bind(QHostAddress(QHostAddress::LocalHost),quint16(0)));
    const auto port=QString::number(reserve.localPort());
    reserve.close();
    w.panelView(PanelId::Connection)->applyFields({
        {"cbox_CommuteChoose",QVariantMap{{"index",0}}},
        {"cbox_LocakIP",QVariantMap{{"text","127.0.0.1"}}},{"edit_LocalPort",port},
        {"edit_TargetIP","127.0.0.1"},{"edit_TargetPort","9001"}});
    auto *panel=w.panelWidget(PanelId::Connection);
    panel->findChild<QPushButton *>("pbtn_OpenNet")->click();
    QTRY_COMPARE(model.connectionState(communication::Channel::Udp),communication::ConnectionState::Ready);
    w.showPanel(PanelId::InfoPanel);
    model.setCameraLocked(true);
    model.setDeformationScale(20.);
    visualization::ScalarColorSettings colors;
    colors.enabled=true;
    colors.rangeMode=visualization::ColorRangeMode::Automatic;
    QVERIFY(model.setScalarColorSettings(colors));
    auto *vtk=w.renderHost()->surface()->findChild<QVTKOpenGLNativeWidget *>();
    QVERIFY(vtk && vtk->isVisible());

    // Five seconds of reference, one full pass and five scans after wrap.
    const int interval=qEnvironmentVariable("YZX_UDP_INTERVAL_MS","100").toInt();
    QVERIFY(interval>=20 && interval<=200);
    const int warmup=(5000+interval-1)/interval, count=scans.size()+5;
    int parsed=0, solved=0, shown=0, last=0, solvedFirstPass=0;
    double minUy=0, maxUy=0;
    QVector<qint64> latency;
    QImage samples[3];
    QObject observer;
    connect(&model.protocol(),&protocol::ProtocolControl::frameParsed,&observer,
            [&](const core::FrameSnapshotPtr &snapshot) {
        QCOMPARE(snapshot->source.transport,core::TransportKind::Udp);
        QCOMPARE(snapshot->source.address,QStringLiteral("127.0.0.1"));
        QCOMPARE(snapshot->protocolId,QStringLiteral("mp.wavelength"));
        const auto frame=std::dynamic_pointer_cast<const core::WavelengthFrame>(snapshot->data);
        QVERIFY(frame && frame->records.size()==30);
        QCOMPARE(frame->sequence,quint32(parsed+1));
        const auto expected=parsed<warmup ? zero : scans.at((parsed-warmup)%scans.size()).toArray();
        QCOMPARE(expected.size(),30);
        for (int i=0;i<30;++i) {
            const auto &r=frame->records.at(i);
            QCOMPARE(int(r.channel),1+2*(i/6));
            QCOMPARE(int(r.sensor),1+i%6);
            QVERIFY(r.wavelength==float(expected.at(i).toDouble()));
        }
        ++parsed;
    });
    connect(&model.calculation(),&Calculation::CalculationControl::resultReady,&observer,
            [&](const core::CalculationResultPtr &r) {
        const auto frame=std::dynamic_pointer_cast<const core::WavelengthFrame>(r->sourceFrame->data);
        QVERIFY(frame);
        const int scan=int(frame->sequence)-warmup;
        if (scan>0 && scan<=scans.size()) ++solvedFirstPass;
        QCOMPARE(r->algorithmId,QStringLiteral("YZX.Five.IFE"));
        QCOMPARE(r->strains.size(),30);
        QCOMPARE(r->nodeDofs.size(),46);
        QCOMPARE(r->displacementMap.size(),model.originalModel()->size());
        ++solved;
    });
    connect(&model.visualization(),&visualization::VisualizationControl::displayedPointsUpdated,
            &observer,[&] {
        const auto result=model.displayedResult();
        if (!result) return;
        const auto frame=std::dynamic_pointer_cast<const core::WavelengthFrame>(result->sourceFrame->data);
        QVERIFY(frame);
        const int seq=int(frame->sequence);
        if (seq==last) return;
        QVERIFY(seq>last);
        last=seq;
        ++shown;
        const int scan=seq-warmup;
        if (scan<1 || scan>scans.size()) return;
        latency.append(result->sourceFrame->receivedAtUtc.msecsTo(QDateTime::currentDateTimeUtc()));
        const double uy=result->nodeDofs.at(13);
        if (latency.size()==1) minUy=maxUy=uy;
        minUy=qMin(minUy,uy);
        maxUy=qMax(maxUy,uy);
        const int stage=scan<=138 ? 0 : scan<=277 ? 1 : 2;
        // Read the actual OpenGL buffer after the synchronous VTK Render() returns.
        const int stageStart[]={1,139,278};
        if (samples[stage].isNull() && scan>=stageStart[stage]+10) {
            QTimer::singleShot(0,&observer,[&,stage] {
                samples[stage]=vtk->grabFramebuffer();
                const auto out=qEnvironmentVariable("YZX_UDP_SCREENSHOTS");
                if (!out.isEmpty())
                    QVERIFY(w.grab().save(QDir(out).filePath(QString("yzx-udp-0%1.png").arg(stage+1))));
            });
        }
    });
    QProcess sender;
    sender.setWorkingDirectory(root.filePath("tools/yzx"));
    sender.setProcessChannelMode(QProcess::MergedChannels);
    sender.start("cmd.exe",{"/d","/c","Start-YZX-UDP.cmd","--port",port,
                            "--interval",QString::number(interval),"--count",QString::number(count)});
    QVERIFY(sender.waitForStarted());
    if (bundle) {
        QTRY_VERIFY(parsed > 0);
        panel->findChild<QPushButton *>("pbtn_WaveLengthReset")->click();
        QTRY_VERIFY(model.state().fbgConfigured);
        QVERIFY(parsed < warmup);
    }
    panel->findChild<QPushButton *>("pbtn_CalculationStart")->click();
    QTRY_VERIFY(model.state().solving && !model.state().yzxReplaying);
    w.findChild<QAction *>("actionStart")->trigger();
    QTRY_COMPARE(model.state().display,application::DisplayState::Running);
    QTRY_COMPARE_WITH_TIMEOUT(sender.state(),QProcess::NotRunning,(warmup+count)*interval+15000);
    const auto log=sender.readAll();
    QVERIFY2(sender.exitStatus()==QProcess::NormalExit && sender.exitCode()==0,log.constData());
    QTRY_COMPARE(parsed,warmup+count);
    QTRY_COMPARE(last,parsed);
    QVERIFY(!model.state().yzxReplaying);
    for (const auto &sample : samples) QVERIFY(!sample.isNull());
    QVERIFY(samples[0]!=samples[1] && samples[1]!=samples[2] && samples[0]!=samples[2]);
    QVERIFY(maxUy-minUy>5.);
    std::sort(latency.begin(),latency.end());
    qInfo()<<"YZX UDP interval ms"<<interval<<"parsed/solved/displayed"<<parsed<<solved<<shown
           <<"first pass solved/displayed"<<solvedFirstPass<<latency.size()<<"UY3 mm"<<minUy<<maxUy
           <<"median/p95 ms to mesh update"<<latency[latency.size()/2]<<latency[latency.size()*95/100];
 }
#endif
 void yzxReplay() {
    using namespace fosd;
    if (!qEnvironmentVariableIsSet("YZX_MODEL_ROOT"))
        QSKIP("Run tools/yzx/prepare.py and set YZX_MODEL_ROOT");
    ParameterTestIsolation settings;
    settings.reset();
    const auto old=qgetenv("FOSD_MODEL_ROOT");
    qputenv("FOSD_MODEL_ROOT",qgetenv("YZX_MODEL_ROOT"));
    ClassicWorkbench w;
    w.show();
    w.selectPage(1);
    QVERIFY(QTest::qWaitForWindowExposed(&w));
    auto &model=w.model();
    auto *page=w.panelWidget(ui::classic::PanelId::Visualization);
    auto *methods=page->findChild<QComboBox *>("cbox_ReconstructionMethod");
    auto *panel=w.panelWidget(ui::classic::PanelId::ReplayPanel);
    auto *replay=panel->findChild<QPushButton *>("pbtn_YzxReplay");
    auto *progress=panel->findChild<QLabel *>("label_ReplayFrame");
    auto *status=panel->findChild<QLabel *>("label_ReplayStatus");
    auto *open=page->findChild<QAction *>("actionReplayDock");
    auto *dock=qobject_cast<QDockWidget *>(panel->parentWidget());
    QVERIFY(methods && replay && progress && status && open && dock);
    QCOMPARE(page->findChildren<QPushButton *>("pbtn_YzxReplay").size(),1);
    QVERIFY(!replay->isVisible());
    dock->close();
    open->trigger();
    QTRY_VERIFY(!dock->visibleRegion().isEmpty());
    QVERIFY(!replay->isVisible());
    methods->setCurrentIndex(3);
    QVERIFY(QMetaObject::invokeMethod(methods, "activated", Q_ARG(int, 3)));
    if (old.isNull()) qunsetenv("FOSD_MODEL_ROOT"); else qputenv("FOSD_MODEL_ROOT",old);
    QCOMPARE(model.state().reconstructionMethod,Calculation::ReconstructionMethod::YzxFiveIfe);
    QTRY_VERIFY(model.state().hasModel && !model.state().modelPending);
    QTRY_VERIFY(replay->isEnabled() && replay->isVisible());
    // The original detailed mesh is retained for repeatable A/B measurements.
    const bool detailed=qEnvironmentVariableIsSet("YZX_DETAILED");
    if (detailed) {
        QCOMPARE(model.modelPolygonCount(),qint64(260600));
    } else {
        QVERIFY(model.modelPolygonCount()>0 && model.modelPolygonCount()<30000);
        QVERIFY(model.originalModel()->size()<18000);
    }
    model.setDeformationScale(20.);
    visualization::ScalarColorSettings colors;
    colors.enabled=true;
    colors.rangeMode=visualization::ColorRangeMode::Automatic;
    QVERIFY(model.setScalarColorSettings(colors));
    QVector<qint64> latency;
    quint64 lastFrame=0;
    QTimer monitor;
    connect(&monitor,&QTimer::timeout,&w,[&] {
        const auto frame=model.displayedResult();
        if (!frame || frame->sourceFrame->revision==lastFrame) return;
        lastFrame=frame->sourceFrame->revision;
        latency.append(frame->sourceFrame->receivedAtUtc.msecsTo(QDateTime::currentDateTimeUtc()));
    });
    monitor.start(5);
    replay->click();
    QTRY_VERIFY(model.state().yzxReplaying && model.displayedResult());
    const auto a=model.displayedResult();
    QCOMPARE(a->algorithmId,QStringLiteral("YZX.Five.IFE"));
    QCOMPARE(a->nodeDofs.size(),46);
    QCOMPARE(a->strains.size(),30);
    QCOMPARE(a->displacementMap.size(),model.originalModel()->size());
    QTRY_VERIFY(model.displayedResult() && model.displayedResult()->sourceFrame->revision>=
                a->sourceFrame->revision+5);
    QTRY_VERIFY_WITH_TIMEOUT(latency.size()>=13,15000);
    monitor.stop();
    latency.removeFirst(); // Exclude the first render.
    std::sort(latency.begin(),latency.end());
    qInfo()<<"YZX triangles, median replay-to-display ms"<<model.modelPolygonCount()
           <<latency[latency.size()/2];
    const auto b=model.displayedResult();
    QVERIFY(a->nodeDofs!=b->nodeDofs);
    qInfo()<<"YZX points, frames, first and last UY3 (mm)"<<a->displacementMap.size()
           <<a->sourceFrame->revision<<b->sourceFrame->revision<<a->nodeDofs[13]<<b->nodeDofs[13];
    if (qEnvironmentVariableIsSet("YZX_SCREENSHOT")) {
        auto *vtk=page->findChild<QVTKOpenGLNativeWidget *>();
        QVERIFY(vtk);
        QVERIFY(vtk->grabFramebuffer().save(qEnvironmentVariable("YZX_SCREENSHOT")));
    }
    QTRY_VERIFY(progress->text().contains("/ 417"));
    if (qEnvironmentVariableIsSet("YZX_WINDOW_SCREENSHOT"))
        QVERIFY(w.grab().save(qEnvironmentVariable("YZX_WINDOW_SCREENSHOT")));
    page->findChild<QAction *>("actionPause")->trigger();
    QCOMPARE(model.state().display,application::DisplayState::Paused);
    QCOMPARE(status->text(),QString::fromUtf8("已暂停"));
    const auto paused=model.displayedResult();
    QTest::qWait(250);
    QCOMPARE(model.displayedResult().get(),paused.get());
    page->findChild<QAction *>("actionStart")->trigger();
    QCOMPARE(model.state().display,application::DisplayState::Running);
    QTRY_VERIFY(model.displayedResult() && model.displayedResult()->sourceFrame->revision>
                b->sourceFrame->revision);
    replay->click();
    QVERIFY(!model.state().yzxReplaying && !model.state().solving);
    QVERIFY(!model.result());
    QVERIFY(model.setReconstructionMethod(Calculation::ReconstructionMethod::ModelPreview));
    QVERIFY(!model.originalModel());
    QVERIFY(progress->text().isEmpty());
    QVERIFY(!replay->isVisible());
 }
 void switchReconstructionMethod() {
    using namespace fosd;
    using Calculation::ReconstructionMethod;
    using communication::ConnectionState;
    using ui::classic::PanelId;
    ParameterTestIsolation settings;
    settings.reset();
    QTemporaryDir dir;
    const auto path = dir.filePath(QStringLiteral("film.stl"));
    QFile stl(path);
    QVERIFY(stl.open(QIODevice::WriteOnly));
    stl.write("solid film\nfacet normal 0 0 1\nouter loop\nvertex 250 310 0\n"
              "vertex 450 310 0\nvertex 250 410 0\nendloop\nendfacet\nendsolid film\n");
    stl.close();

    ClassicWorkbench w;
    w.show();
    w.selectPage(1);
    auto &model = w.model();
    auto &protocol = model.protocol();
    auto *page = w.panelWidget(PanelId::Visualization);
    auto *methods = page->findChild<QComboBox *>("cbox_ReconstructionMethod");
    auto *capture = page->findChild<QPushButton *>("pbtn_CaptureImuReference");
    auto *status = page->findChild<QLabel *>("label_ReconstructionStatus");
    auto *start = page->findChild<QAction *>("actionStart");
    auto *pause = page->findChild<QAction *>("actionPause");
    auto *stop = page->findChild<QAction *>("actionStop");
    auto *reset = page->findChild<QAction *>("actionReset");
    auto *pointStatus = page->findChild<QStatusBar *>("statusBar_SelectedPoint");
    auto *modelPanel = w.panelWidget(PanelId::ModelPanel);
    auto *scale = modelPanel->findChild<QDoubleSpinBox *>("spin_DeformationScale");
    auto *scalar = modelPanel->findChild<QPushButton *>("pbtn_ScalarSet");
    auto *scalarField = modelPanel->findChild<QComboBox *>("cbox_ScalarSelect");
    auto *realScale = modelPanel->findChild<QLabel *>("label_SurfaceDisplayMode");
    auto *info = w.panelWidget(PanelId::InfoPanel);
    auto *metric = info->findChild<QLabel *>("lab_ResultMetric");
    auto *metricValue = info->findChild<QLabel *>("lab_MaxDeformation");
    auto *keyPoints = w.panelWidget(PanelId::KeyPointSelect);
    auto *coordinates = keyPoints->findChild<QRadioButton *>("radioButton");
    auto *pointTable = keyPoints->findChild<QTableWidget *>("tablew_PointPara");
    QVERIFY(methods && capture && status && start && pause && stop && reset && pointStatus);
    QVERIFY(scale && scalar && scalarField && realScale && metric && metricValue);
    QVERIFY(coordinates && pointTable);
    QCOMPARE(methods->count(), 8);
    QVERIFY(methods->itemText(0).startsWith(QString::fromUtf8("空预设")));
    for (int i = 1; i <= 3; ++i)
        QVERIFY(methods->itemText(i).startsWith("FBG"));
    QVERIFY(methods->itemText(3).contains("YZX"));
    for (int i = 4; i <= 7; ++i)
        QVERIFY(methods->itemText(i).startsWith("IMU"));
    QVERIFY(methods->itemText(6).contains("Lagrange"));
    QVERIFY(methods->itemText(7).contains("Q8"));
    QCOMPARE(methods->currentIndex(), 0);
    QVERIFY(capture->isHidden());
    QVERIFY(!capture->isEnabled());
    QTest::keyClick(methods, Qt::Key_Down);
    QCOMPARE(model.state().reconstructionMethod, ReconstructionMethod::HyyIfe);

    Calculation::CalculationConfiguration calibration;
    calibration.strainCalibration.A = 1.0;
    calibration.strainCalibration.originalWavelength.assign(12, 1550.0);
    for (int channel = 0; channel < 12; ++channel) {
        calibration.channelCalibration.channelIndices.push_back(channel);
        calibration.channelCalibration.calibrationFactors.push_back(1.0);
    }
    QVERIFY(model.applyCalibration(calibration));
    QVERIFY(model.loadModel(path));
    QTRY_VERIFY(model.state().fbgConfigured && !model.state().modelPending);
    QVERIFY(model.state().imuModelSupported);
    QVERIFY(!start->isEnabled());
    QVERIFY(model.setCalculationRunning(true));
    QVERIFY(start->isEnabled());
    start->trigger();
    protocol.parseFrame(communication::Channel::Tcp, jcs(0.02f));
    QTRY_VERIFY(model.result());
    const auto fbg = model.result();
    QCOMPARE(fbg->algorithmId, QStringLiteral("HYY.IFE"));

    auto select = [methods](int index) {
        methods->setCurrentIndex(index);
        return QMetaObject::invokeMethod(methods, "activated", Q_ARG(int, index));
    };
    QVERIFY(select(4));
    QCOMPARE(model.state().reconstructionMethod, ReconstructionMethod::ImuBSpline);
    QVERIFY(capture->isVisible());
    QVERIFY(!capture->isEnabled() && !model.result());
    QCOMPARE(status->text(), QString::fromUtf8("请在 IMU 采集页启动采集"));
    model.calculation().resultReady(fbg);
    QVERIFY(!model.result());
    protocol.imuStateChanged(ConnectionState::Connected);
    QVERIFY(!capture->isEnabled());

    const auto imuRound = [](quint64 revision, double slope) {
        auto frame = std::make_shared<core::ImuFrame>();
        frame->sequence = revision;
        const double angle = -std::atan(slope) / 2.0;
        for (int i = 0; i < core::ImuCount; ++i) {
            frame->samples[i].address = quint8(core::ImuFirstAddress + i);
            frame->samples[i].quaternionWxyz = {{std::cos(angle), 0, std::sin(angle), 0}};
        }
        core::FrameSnapshot snapshot;
        snapshot.protocolId = QStringLiteral("wit-modbus-rtu");
        snapshot.revision = revision;
        snapshot.data = frame;
        return std::make_shared<const core::FrameSnapshot>(snapshot);
    };
    protocol.imuFrameReady(imuRound(1, 0.0));
    QVERIFY(capture->isEnabled());
    capture->click();
    QTRY_VERIFY(model.state().imuReferenceReady);
    QCOMPARE(status->text(), QString::fromUtf8("IMU 参考帧已设置"));
    QVERIFY(start->isEnabled());
    start->trigger();
    const auto target = imuRound(2, 0.1);
    protocol.imuFrameReady(target);
    model.calculation().submitFrame(target);
    QTRY_VERIFY(model.result());
    const auto imu = model.result();
    QCOMPARE(imu->algorithmId, QStringLiteral("IMU.BSpline"));
    QTRY_VERIFY(qAbs(model.visualization().selectPoint(0).displacementMm[2] - 20.0) < 1e-9);

    QVERIFY(select(1));
    QCOMPARE(model.state().reconstructionMethod, ReconstructionMethod::HyyIfe);
    QVERIFY(capture->isHidden());
    QVERIFY(!model.result());
    model.calculation().resultReady(imu);
    QVERIFY(!model.result());
    protocol.parseFrame(communication::Channel::Tcp, jcs(0.04f));
    QTRY_VERIFY(model.result());
    QCOMPARE(model.result()->algorithmId, QStringLiteral("HYY.IFE"));

    QVERIFY(select(4));
    QVERIFY(capture->isVisible());
    QVERIFY(model.state().imuReferenceReady);
    QVERIFY(start->isEnabled());
    start->trigger();
    protocol.imuStateChanged(ConnectionState::Closed);
    QCOMPARE(model.state().display, application::DisplayState::Stopped);
    QVERIFY(!start->isEnabled() && !pause->isEnabled() && !stop->isEnabled());
    QVERIFY(!model.state().imuReferenceReady && !model.result() && !capture->isEnabled());
    protocol.imuStateChanged(ConnectionState::Connected);
    QVERIFY(!capture->isEnabled());
    scale->setValue(5.0);
    QVERIFY(QMetaObject::invokeMethod(scale, "editingFinished"));
    scalar->click();
    QVERIFY(model.scalarColorSettings().enabled);
    stop->trigger();
    QTest::keyClick(methods, Qt::Key_Down);
    QCOMPARE(model.state().reconstructionMethod, ReconstructionMethod::ImuBSplineSurface);
    QVERIFY(!model.state().imuReferenceReady && capture->isHidden());
    QVERIFY(!scale->isEnabled() && !scalar->isEnabled() && !scalarField->isEnabled());
    QVERIFY(!realScale->isHidden() && !start->isEnabled());
    QCOMPARE(metric->text(), QString::fromUtf8("曲面高度范围："));
    QCOMPARE(metricValue->text(), QStringLiteral("--"));
    QVERIFY(model.displayAllKeyPoints());
    coordinates->click();
    QCOMPARE(coordinates->text(), QString::fromUtf8("显示曲面坐标"));
    QCOMPARE(pointTable->horizontalHeaderItem(3)->text(), QStringLiteral("Z (mm)"));
    QCOMPARE(pointTable->item(0, 3)->text(), QStringLiteral("--"));
    const auto firstSurface = imuRound(3, 0.15);
    protocol.imuFrameReady(firstSurface);
    QVERIFY(start->isEnabled());
    start->trigger();
    model.calculation().submitFrame(firstSurface);
    QTRY_VERIFY(model.result());
    QCOMPARE(model.result()->geometrySource, core::GeometrySource::SurfacePositions);
    QCOMPARE(model.result()->algorithmId, QStringLiteral("IMU.BSpline.Surface"));
    QVERIFY(model.result()->displacementMap.isEmpty());
    QTRY_VERIFY(qAbs(model.visualization().selectPoint(0).displayPositionMm[2] - 30.0) < 1e-9);
    QVERIFY(pointStatus->currentMessage().contains(QString::fromUtf8("曲面坐标")));
    QTRY_COMPARE(metricValue->text(), QString::fromUtf8("30 至 60 mm"));
    QCOMPARE(pointTable->item(0, 3)->text(), QStringLiteral("30.00"));

    pause->trigger();
    const auto nextSurface = imuRound(4, 0.2);
    protocol.imuFrameReady(nextSurface);
    model.calculation().submitFrame(nextSurface);
    QTRY_VERIFY(model.result() && model.result()->sourceFrame == nextSurface);
    QCOMPARE(metricValue->text(), QString::fromUtf8("30 至 60 mm"));
    start->trigger();
    QTRY_COMPARE(metricValue->text(), QString::fromUtf8("40 至 80 mm"));
    reset->trigger();
    QCOMPARE(metricValue->text(), QStringLiteral("--"));
    QCOMPARE(pointTable->item(0, 3)->text(), QStringLiteral("--"));

    QVERIFY(select(2));
    QCOMPARE(model.state().reconstructionMethod, ReconstructionMethod::Wing3FbgIfe);
    QVERIFY(capture->isHidden());

    QVERIFY(select(4));
    QVERIFY(!model.result() && !model.state().solving && capture->isVisible());
    QVERIFY(scale->isEnabled() && scalar->isEnabled() && scalarField->isEnabled());
    QVERIFY(realScale->isHidden() && model.scalarColorSettings().enabled);
    QCOMPARE(scale->value(), 5.0);
    QCOMPARE(metric->text(), QString::fromUtf8("最大位移模："));
    QCOMPARE(pointTable->horizontalHeaderItem(3)->text(), QStringLiteral("dZ (mm)"));
 }

 void imuNavigationAndStatus() {
    using fosd::communication::ConnectionState;
    using fosd::ui::classic::PanelId;
    ParameterTestIsolation settings;
    settings.reset();
    ClassicWorkbench workbench;
    auto *pages = workbench.findChild<QStackedWidget *>("stackedWidget");
    auto *imu = workbench.findChild<QPushButton *>("pbtn_Imu");
    auto *legacy = workbench.findChild<QPushButton *>("pbtn_JieTiaoYi");
    auto *plot = workbench.findChild<QPushButton *>("pbtn_3DPlot");
    auto *table = workbench.findChild<QTableWidget *>("table_ImuStatus");
    QVERIFY(pages && imu && legacy && plot && table);
    QCOMPARE(legacy->text(), QString::fromUtf8("解调仪采集"));
    imu->click();
    auto *imuPage = qobject_cast<QScrollArea *>(pages->currentWidget());
    QVERIFY(imuPage);
    QCOMPARE(imuPage->widget()->objectName(), QStringLiteral("page_ImuAcquisition"));
    QVERIFY(imu->isChecked() && !legacy->isChecked());
    QCOMPARE(table->rowCount(), 8);

    auto &protocol = workbench.model().protocol();
    protocol.imuStateChanged(ConnectionState::Connected);
    fosd::core::ImuQuaternionSample sample;
    sample.address = 0x51;
    sample.quaternionWxyz = {{1, 0, 0, 1}};
    sample.receivedAtUtc = QDateTime::currentDateTimeUtc();
    protocol.imuSampleReady(sample);
    QCOMPARE(table->item(1, 1)->text(), QString::fromUtf8("在线"));
    QCOMPARE(table->item(1, 4)->text(), QStringLiteral("90.00"));
    QCOMPARE(table->item(0, 1)->text(), QString::fromUtf8("等待读取"));

    fosd::protocol::ProtocolError error;
    error.imuAddress = 0x50;
    error.message = QStringLiteral("timeout");
    protocol.imuErrorOccurred(error);
    QCOMPARE(table->item(0, 1)->text(), QString::fromUtf8("无有效响应"));
    QCOMPARE(table->item(1, 4)->text(), QStringLiteral("90.00"));
    plot->click();
    QCOMPARE(pages->currentWidget(), workbench.panelWidget(PanelId::Visualization));
    legacy->click();
    auto *connectionPage = qobject_cast<QScrollArea *>(pages->currentWidget());
    QVERIFY(connectionPage);
    QCOMPARE(connectionPage->widget(), workbench.panelWidget(PanelId::Connection));
    protocol.imuStateChanged(ConnectionState::Closed);
    QCOMPARE(table->item(1, 1)->text(), QString::fromUtf8("未采集"));
    QCOMPARE(table->item(1, 4)->text(), QString::fromUtf8("—"));
 }

 void imuMountingOrderControls() {
    using namespace fosd;
    ParameterTestIsolation settings;
    settings.reset();
    config::ParameterStore store;
    Calculation::ImuMountingOrder saved;
    std::swap(saved.sensorAddresses[0], saved.sensorAddresses[4]);
    QVERIFY(store.write(saved));

    ClassicWorkbench workbench;
    workbench.show();
    auto *imu = workbench.findChild<QPushButton *>("pbtn_Imu");
    QVERIFY(imu);
    imu->click();
    auto *lowY = workbench.findChild<QComboBox *>("combo_ImuMounting1");
    auto *highY = workbench.findChild<QComboBox *>("combo_ImuMounting5");
    auto *apply = workbench.findChild<QPushButton *>("pbtn_ImuMountingApply");
    auto *reset = workbench.findChild<QPushButton *>("pbtn_ImuMountingReset");
    auto *open = workbench.findChild<QPushButton *>("pbtn_ImuMountingOpen");
    auto *status = workbench.findChild<QLabel *>("label_ImuMountingStatus");
    QVERIFY(lowY && highY && apply && reset && open && status);
    open->click();
    QTRY_VERIFY(apply->isVisible());
    QTRY_COMPARE(lowY->currentData().toInt(), 0x54);
    QCOMPARE(highY->currentData().toInt(), 0x50);
    QVERIFY(!apply->isEnabled());
    QVERIFY(reset->isEnabled());

    auto &calculation = workbench.model().calculation();
    QSignalSpy accepted(&calculation, &Calculation::CalculationControl::imuMountingOrderAccepted);
    lowY->setCurrentIndex(lowY->findData(0x50));
    QVERIFY(!apply->isEnabled());
    QCOMPARE(status->text(), QString::fromUtf8("每个设备地址只能使用一次。"));
    highY->setCurrentIndex(highY->findData(0x54));
    QVERIFY(apply->isEnabled());
    apply->click();
    QVERIFY(!lowY->isEnabled());
    QVERIFY(!apply->isEnabled());
    QTRY_COMPARE(accepted.count(), 1);
    QVERIFY(accepted.at(0).at(1).toBool());
    QVERIFY(lowY->isEnabled());
    QVERIFY(!apply->isEnabled());
    QVERIFY(status->text().contains(QString::fromUtf8("参考帧")));
    QVERIFY(store.read(&saved));
    const Calculation::ImuMountingOrder defaults;
    QVERIFY(saved.sensorAddresses == defaults.sensorAddresses);

    open->click();
    QTRY_VERIFY(apply->isVisible());
    lowY->setCurrentIndex(lowY->findData(0x54));
    highY->setCurrentIndex(highY->findData(0x50));
    apply->click();
    QTRY_COMPARE(accepted.count(), 2);
    QVERIFY(store.read(&saved));
    QCOMPARE(saved.sensorAddresses[0], 0x54);
    QCOMPARE(saved.sensorAddresses[4], 0x50);
    open->click();
    QTRY_VERIFY(apply->isVisible());
    reset->click();
    QCOMPARE(lowY->currentData().toInt(), 0x50);
    QCOMPARE(highY->currentData().toInt(), 0x54);
    QVERIFY(apply->isEnabled());
    QVERIFY(store.read(&saved));
    QCOMPARE(saved.sensorAddresses[0], 0x54);
    QCOMPARE(accepted.count(), 2);

    const QByteArray runtimePath = qgetenv("FOSD_CONFIG_FILE");
    const QTemporaryDir unwritable;
    QVERIFY(unwritable.isValid());
    qputenv("FOSD_CONFIG_FILE", unwritable.filePath("core-defaults.ini").toUtf8());
    apply->click();
    QTRY_VERIFY(status->text().startsWith(QString::fromUtf8("保存安装顺序失败")));
    qputenv("FOSD_CONFIG_FILE", runtimePath);
    QCOMPARE(accepted.count(), 2);
    open->click();
    QTRY_VERIFY(apply->isVisible());
    QVERIFY(apply->isEnabled());
    QVERIFY(store.read(&saved));
    QCOMPARE(saved.sensorAddresses[0], 0x54);

    apply->click();
    QTRY_COMPARE(accepted.count(), 3);
    QVERIFY(store.read(&saved));
    QVERIFY(saved.sensorAddresses == defaults.sensorAddresses);
 }

 void imuRecordingControls() {
    using namespace fosd;
    using ui::classic::PanelId;
    ParameterTestIsolation settings;
    settings.reset();
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    TestWindow window;
    auto *imuPage = window.findChild<QWidget *>("page_ImuAcquisition");
    QVERIFY(imuPage);
    auto *save = imuPage->findChild<QPushButton *>("pbtn_ImuSave");
    auto *path = imuPage->findChild<QLineEdit *>("line_ImuSavePath");
    auto *status = imuPage->findChild<QLabel *>("label_ImuSaveStatus");
    auto *connectionSave = window.panelWidget(PanelId::Connection)->findChild<QPushButton *>("pbtn_SaveDynamic");
    QVERIFY(save && path && status && connectionSave);
    window.selectPage(2);
    window.show();
    QVERIFY(save->isVisible() && path->isVisible() && path->isReadOnly());

    auto &storage = window.model().calculation().storage();
    QSignalSpy started(&storage, &storage::StorageControl::started);
    QSignalSpy stopped(&storage, &storage::StorageControl::stopped);
    QSignalSpy written(&storage, &storage::StorageControl::batchWritten);
    save->click(); // File selection cancelled.
    QCOMPARE(started.count(), 0);
    QCOMPARE(status->text(), QString::fromUtf8("未保存"));

    window.selectedFile = dir.filePath("imu.csv");
    save->click();
    QVERIFY(!save->isEnabled());
    QCOMPARE(QDir::fromNativeSeparators(path->text()), window.selectedFile);
    QTRY_COMPARE(started.count(), 1);
    QCOMPARE(status->text(), QString::fromUtf8("保存中"));
    QTRY_VERIFY(connectionSave->isChecked());

    core::FrameSnapshot snapshot;
    snapshot.protocolId = QStringLiteral("wit-modbus-rtu");
    snapshot.revision = 1;
    snapshot.receivedAtUtc = QDateTime::currentDateTimeUtc();
    core::ImuFrame round;
    round.sequence = 1;
    for (int i = 0; i < core::ImuCount; ++i) {
        auto &sample = round.samples[i];
        sample.address = quint8(core::ImuFirstAddress + i);
        sample.quaternionWxyz = {{1.0, 0.0, 0.0, 0.0}};
        sample.receivedAtUtc = snapshot.receivedAtUtc;
    }
    snapshot.data = std::make_shared<const core::ImuFrame>(round);
    window.model().protocol().imuFrameReady(std::make_shared<const core::FrameSnapshot>(snapshot));
    QTRY_COMPARE(written.count(), 1);
    QCOMPARE(written.first()[2].toInt(), core::ImuCount);

    window.selectPage(0);
    connectionSave->click();
    QTRY_COMPARE(stopped.count(), 1);
    QCOMPARE(status->text(), QString::fromUtf8("已停止保存"));
    QFile csv(window.selectedFile);
    QVERIFY(csv.open(QIODevice::ReadOnly));
    QCOMPARE(csv.readAll().count(",imu_quaternion,raw,"), core::ImuCount);

    auto *autoName = window.panelWidget(PanelId::Connection)->findChild<QCheckBox *>("ckbox_SaveAutoName");
    QVERIFY(autoName && autoName->isChecked());
    autoName->click();
    window.selectedFile = dir.filePath("imu.sqlite");
    connectionSave->click();
    QTRY_COMPARE(started.count(), 2);
    QCOMPARE(QDir::fromNativeSeparators(path->text()), window.selectedFile);
    window.selectPage(2);
    save->click();
    QTRY_COMPARE(stopped.count(), 2);
    QTRY_VERIFY(!connectionSave->isChecked());

    window.selectedFile = dir.filePath("directory.csv");
    QVERIFY(QDir().mkdir(window.selectedFile));
    save->click();
    QTRY_VERIFY(status->text().contains(QString::fromUtf8("存储失败")));
    QVERIFY(save->isEnabled());
 }

 void imuHardwareMonitor() {
    const QString portName = qEnvironmentVariable("FOSD_TEST_IMU_HARDWARE_PORT");
    if (portName.isEmpty())
        QSKIP("Set FOSD_TEST_IMU_HARDWARE_PORT to a dedicated eight-device IMU hub");
    ParameterTestIsolation settings;
    settings.reset();
    ClassicWorkbench workbench;
    auto *port = workbench.findChild<QComboBox *>("combo_ImuPort");
    auto *baud = workbench.findChild<QComboBox *>("combo_ImuBaud");
    auto *table = workbench.findChild<QTableWidget *>("table_ImuStatus");
    auto *start = workbench.findChild<QPushButton *>("pbtn_ImuStart");
    auto *stop = workbench.findChild<QPushButton *>("pbtn_ImuStop");
    QVERIFY(port && baud && table && start && stop);
    QVERIFY(port->findData(portName) >= 0);
    port->setCurrentIndex(port->findData(portName));
    baud->setCurrentIndex(baud->findData(115200));
    workbench.findChild<QPushButton *>("pbtn_Imu")->click();
    auto &protocol = workbench.model().protocol();
    QSignalSpy frames(&protocol, &fosd::protocol::ProtocolControl::imuFrameReady);
    QSignalSpy errors(&protocol, &fosd::protocol::ProtocolControl::imuErrorOccurred);
    start->click();
    QTRY_VERIFY(frames.count() >= 10);
    QCOMPARE(errors.count(), 0);
    for (int row = 0; row < 8; ++row) {
        QCOMPARE(table->item(row, 1)->text(), QString::fromUtf8("在线"));
        for (int col = 2; col <= 4; ++col) {
            bool numeric = false;
            table->item(row, col)->text().toDouble(&numeric);
            QVERIFY(numeric);
        }
    }
    stop->click();
    QTRY_VERIFY(start->isEnabled());
    for (int row = 0; row < 8; ++row)
        QCOMPARE(table->item(row, 1)->text(), QString::fromUtf8("未采集"));
 }

 void emptyModelViewportGuard() {
  using namespace fosd::ui::classic;
  ParameterTestIsolation isolated; isolated.reset();
  QTemporaryDir directory;
  TestWindow w; w.resize(1500,1000); w.show(); w.selectPage(1);
  QVERIFY(QTest::qWaitForWindowExposed(&w));
  auto *page=w.panelWidget(PanelId::Visualization);
  auto *hint=page->findChild<QWidget *>("widget_ModelPlaceholder");
  auto *card=page->findChild<QFrame *>("frame_ModelPlaceholder");
  auto *vtk=w.renderHost()->surface()->findChild<QVTKOpenGLNativeWidget *>();
  QVERIFY(hint && card && vtk); QTRY_VERIFY(hint->isVisible());
  QVERIFY(!hint->isWindow()); QVERIFY(!card->isWindow());
  QVERIFY(!vtk->isEnabled()); QVERIFY(!w.renderHost()->surface()->isEnabled());
  auto verifyCentered=[&] {
   return hint->geometry()==w.renderHost()->geometry() &&
     (card->mapTo(hint,card->rect().center())-hint->rect().center()).manhattanLength()<=2;
  };
  QTRY_VERIFY(verifyCentered());
  int mouseEvents=0;
  vtkNew<vtkCallbackCommand> mouseObserver;
  mouseObserver->SetClientData(&mouseEvents);
  mouseObserver->SetCallback([](vtkObject *, unsigned long, void *clientData, void *) {
   ++(*static_cast<int *>(clientData));
  });
  unsigned long mouseTags[4] = {0, 0, 0, 0};
  if (auto *iren = vtk->interactor()) {
   mouseTags[0] = iren->AddObserver(vtkCommand::LeftButtonPressEvent, mouseObserver);
   mouseTags[1] = iren->AddObserver(vtkCommand::MouseMoveEvent, mouseObserver);
   mouseTags[2] = iren->AddObserver(vtkCommand::LeftButtonReleaseEvent, mouseObserver);
   mouseTags[3] = iren->AddObserver(vtkCommand::MouseWheelForwardEvent, mouseObserver);
  }
  const auto camera=w.model().visualization().cameraPose();
  auto blockedInput=[&] {
   const QPoint p=vtk->rect().center();
   QMouseEvent press(QEvent::MouseButtonPress,p,Qt::LeftButton,Qt::LeftButton,Qt::NoModifier);
   QApplication::sendEvent(vtk,&press);
   QMouseEvent move(QEvent::MouseMove,p+QPoint(40,20),Qt::NoButton,Qt::LeftButton,Qt::NoModifier);
   QApplication::sendEvent(vtk,&move);
   QMouseEvent release(QEvent::MouseButtonRelease,p+QPoint(40,20),Qt::LeftButton,Qt::NoButton,Qt::NoModifier);
   QApplication::sendEvent(vtk,&release);
   QWheelEvent wheel(QPointF(p),QPointF(vtk->mapToGlobal(p)),QPoint(),QPoint(0,120),Qt::NoButton,Qt::NoModifier,Qt::NoScrollPhase,false);
   QApplication::sendEvent(vtk,&wheel);
   QTest::keyClick(vtk,Qt::Key_R);
  };
  blockedInput(); QCOMPARE(mouseEvents,0);
  QVERIFY(w.model().visualization().cameraPose().positionMm==camera.positionMm);
  QVERIFY(w.model().visualization().cameraPose().focalPointMm==camera.focalPointMm);
  QTest::mousePress(card,Qt::LeftButton); QTest::mouseMove(card,QPoint(20,20)); QTest::mouseRelease(card,Qt::LeftButton);
  QTRY_VERIFY(verifyCentered());
  hint->setFocus(); QTest::keyClick(hint,Qt::Key_Escape); QVERIFY(hint->isVisible());
  w.resize(w.size()+QSize(80,40)); QCoreApplication::processEvents(); QTRY_VERIFY(verifyCentered());
  auto *top=hint->parentWidget()->childAt(card->mapTo(hint->parentWidget(),card->rect().center()));
  QVERIFY(top && (top==hint || hint->isAncestorOf(top)));
  auto *load=w.panelWidget(PanelId::ModelPanel)->findChild<QPushButton *>("pbtn_ModelLoad");
  QVERIFY(load->isEnabled());
  w.selectedFile=directory.filePath("missing.stl"); load->click();
  QVERIFY(hint->isVisible()); QVERIFY(!vtk->isEnabled());
  QFile file(directory.filePath("model.stl")); QVERIFY(file.open(QIODevice::WriteOnly));
  file.write("solid t\nfacet normal 0 0 1\nouter loop\nvertex 0 0 0\nvertex 10 0 0\nvertex 0 10 0\nendloop\nendfacet\nendsolid t\n"); file.close();
  w.selectedFile=file.fileName(); load->click();
  QTRY_VERIFY(!hint->isVisible() && vtk->isEnabled());
  QTest::mouseClick(vtk,Qt::LeftButton,Qt::NoModifier,vtk->rect().center());
  QVERIFY(mouseEvents>0); mouseEvents=0;
  w.panelWidget(PanelId::ModelPanel)->findChild<QPushButton *>("pbtn_ModelClear")->click();
  QTRY_VERIFY(hint->isVisible() && !vtk->isEnabled());
  blockedInput(); QCOMPARE(mouseEvents,0);
  if (auto *iren = vtk->interactor()) {
   for (unsigned long tag : mouseTags)
    if (tag) iren->RemoveObserver(tag);
  }
 }
 void rawHexAppendix() {
  using namespace fosd; using namespace fosd::ui::classic;
  ParameterTestIsolation isolated; isolated.reset();
  TestWindow w; w.show(); QVERIFY(QTest::qWaitForWindowExposed(&w));
  auto *panel=w.panelWidget(PanelId::Connection);
  auto &transport=w.model().protocol().communication();
  const QByteArray bytes=QByteArray::fromHex("000102ff0d0a")+QByteArray(90,'x')+QByteArray::fromHex("aaccee");
  const auto expected=QString::fromLatin1(bytes.toHex(' ').toUpper());
  const char *checks[]={"ckbox_SerialRawHex","ckbox_UdpRawHex","ckbox_TcpRawHex"};
  const char *logs[]={"ptedit_SerialRec","ptedit_UdpRec","ptedit_TcpRec"};
  for(int i=0;i<3;++i) {
   auto *check=panel->findChild<QCheckBox *>(checks[i]); QVERIFY(check); QVERIFY(!check->isChecked());
   auto *log=panel->findChild<QPlainTextEdit *>(logs[i]); QVERIFY(log);
   emit transport.rawDataReceived(communication::Channel(i),bytes,{});
   if(i==1) {
    communication::DecoderError error; error.channel=communication::Channel::Udp; error.message="debug bytes";
    emit transport.decoderErrorOccurred(error);
   }
   QTRY_VERIFY(!log->toPlainText().isEmpty());
   QVERIFY(!log->toPlainText().contains("AA CC EE"));
   const auto before=log->toPlainText(); check->click();
   QTRY_VERIFY(log->toPlainText().endsWith('\n'+expected));
   QVERIFY(log->toPlainText().startsWith(before));
   QCOMPARE(log->document()->blockCount(),1); // All three lines remain one colored frame.
   QCOMPARE(log->document()->begin().userState(),1);
   check->click(); QTRY_COMPARE(log->toPlainText(),before);
  }
  auto *serialCheck=panel->findChild<QCheckBox *>(checks[0]); serialCheck->click();
  auto *serial=panel->findChild<QPlainTextEdit *>(logs[0]);
  // Send requests use the same optional complete-byte appendix and blue frame.
  emit w.model().sendRequested(communication::Channel::Serial,bytes,{});
  QTRY_COMPARE(serial->document()->blockCount(),2);
  QVERIFY(serial->document()->lastBlock().text().endsWith(expected));
  QCOMPARE(serial->document()->lastBlock().userState(),2);
  emit transport.rawDataReceived(communication::Channel::Serial,QByteArray(70000,'Z'),{});
  QTRY_VERIFY(serial->toPlainText().contains(QString::fromUtf8("原始 Hex 已截断")));
  QVERIFY(serial->toPlainText().contains("65536/70000 B"));
  for(int i=0;i<6;++i) {
   emit transport.rawDataReceived(communication::Channel::Serial,QByteArray(65536,'Z'),{});
   QVERIFY(QMetaObject::invokeMethod(&w.presenter(),"refreshDisplays"));
  }
  QVERIFY(serial->document()->blockCount()<=2);
  QVERIFY(!w.presenter().findChild<QTimer *>("receiveLogCleanupTimer"));
 }
 void markerRadiusSliders() {
  using namespace fosd; using namespace fosd::ui::classic;
  ParameterTestIsolation isolated; isolated.reset();
  QTemporaryDir directory;
  {
   TestWindow w; w.show(); QVERIFY(QTest::qWaitForWindowExposed(&w));
   auto *scene=w.panelWidget(PanelId::ScenePanel);
   auto *key=scene->findChild<QSlider *>("hsd_KeyPointRadius");
   auto *selected=scene->findChild<QSlider *>("hsd_SelectionRadius");
   QVERIFY(key && selected); QVERIFY(!key->hasTracking() && !selected->hasTracking());
   QVERIFY(!key->isEnabled() && !selected->isEnabled());
   const double initial=w.model().displayedPointStyle().radiusMm;
   key->setValue(100); QCOMPARE(w.model().displayedPointStyle().radiusMm,initial);
   QFile model(directory.filePath("points.stl")); QVERIFY(model.open(QIODevice::WriteOnly));
   model.write("solid t\nfacet normal 0 0 1\nouter loop\nvertex 0 0 0\nvertex 10 0 0\nvertex 0 10 0\nendloop\nendfacet\nendsolid t\n"); model.close();
   auto &view=w.model().visualization(); QVERIFY(view.loadModel(model.fileName()));
   QTRY_VERIFY(key->isEnabled() && selected->isEnabled());
   visualization::DisplayedPointDefinition point; point.pointId=0;
   QVERIFY(view.setDisplayedPoints({point})); QVERIFY(view.selectPoint(0).valid);
   const auto original=view.displayedPointStyle(); const auto highlight=view.selectionStyle();
   key->setValue(101); key->setValue(100); // 0.1 mm, independently of selection.
   QCOMPARE(view.displayedPointStyle().radiusMm,0.1);
   QCOMPARE(view.selectionStyle().radiusMm,highlight.radiusMm);
   QVERIFY(view.displayedPointStyle().color==original.color);
   QCOMPARE(view.displayedPointStyle().fontSize,original.fontSize);
   selected->setValue(200); // 1 mm.
   QCOMPARE(view.selectionStyle().radiusMm,1.0);
   QVERIFY(view.selectionStyle().color==highlight.color);
   QCOMPARE(scene->findChild<QLabel *>("lab_KeyPointRadiusValue")->text(),QString("0.1 mm"));
   QCOMPARE(scene->findChild<QLabel *>("lab_SelectionRadiusValue")->text(),QString("1 mm"));
   QCOMPARE(view.keyPoints().size(),3); QCOMPARE(view.displayedPoints().size(),1);
   QVERIFY(view.selectedPoint().valid);
   w.panelWidget(PanelId::ModelPanel)->findChild<QPushButton *>("pbtn_ModelClear")->click();
   QTRY_VERIFY(!key->isEnabled() && !selected->isEnabled());
  }
  // Existing backend persistence must restore both independent sizes on restart.
  TestWindow reopened; reopened.show(); QVERIFY(QTest::qWaitForWindowExposed(&reopened));
  QTRY_COMPARE(reopened.model().displayedPointStyle().radiusMm,0.1);
  QCOMPARE(reopened.model().selectionStyle().radiusMm,1.0);
  auto *scene=reopened.panelWidget(PanelId::ScenePanel);
  QTRY_COMPARE(scene->findChild<QSlider *>("hsd_KeyPointRadius")->value(),100);
  QCOMPARE(scene->findChild<QSlider *>("hsd_SelectionRadius")->value(),200);
 }
 void startupAspectAndVtkSpace() {
  using namespace fosd::ui::classic;
  QTemporaryDir configDir; QVERIFY(configDir.isValid());
  struct RestoreConfig {
   QByteArray old;
   ~RestoreConfig() { if(old.isNull()) qunsetenv("FOSD_CONFIG_FILE"); else qputenv("FOSD_CONFIG_FILE",old); }
  } restore{qgetenv("FOSD_CONFIG_FILE")};
  qputenv("FOSD_CONFIG_FILE",configDir.filePath("startup.ini").toUtf8());
  TestWindow w; w.show(); QVERIFY(QTest::qWaitForWindowExposed(&w));
  const auto available=w.windowHandle()->screen()->availableGeometry();
  const auto initial=w.size();
  const auto minimum=w.minimumSize().expandedTo(w.minimumSizeHint());
  qInfo()<<"Startup sizing check"<<initial<<available<<minimum<<QCursor::pos();
  const int units=qMax((minimum.width()+15)/16,(minimum.height()+8)/9);
  if(units<=qMin(available.width()/16,available.height()/9))
   QCOMPARE(9*w.width(),16*w.height());
  QVERIFY(available.contains(w.frameGeometry()));
  QVERIFY(!w.isFullScreen() && !w.isMaximized());
  auto *brand=w.findChild<QLabel *>("label_XidianBrand");
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
  QVERIFY(brand && brand->isVisible() && !brand->pixmap().isNull());
#else
  QVERIFY(brand && brand->isVisible() && brand->pixmap() && !brand->pixmap()->isNull());
#endif
  QVERIFY(!w.windowIcon().pixmap(32,32).isNull());
  auto *pages=w.findChild<QStackedWidget *>("stackedWidget");
  auto *acquisition=qobject_cast<QScrollArea *>(pages->currentWidget());
  QVERIFY(acquisition);
  w.resize(w.width(), qMin(470, w.height()));
  auto *save=w.panelWidget(PanelId::Connection)->findChild<QPushButton *>("pbtn_SaveDynamic");
  QVERIFY(save);
  const int minimumHeight=acquisition->widget()->minimumHeight();
  acquisition->widget()->setMinimumHeight(acquisition->viewport()->height()+100);
  QTRY_VERIFY(acquisition->verticalScrollBar()->maximum()>0);
  acquisition->ensureWidgetVisible(save);
  QTRY_VERIFY(!save->visibleRegion().isEmpty());
  acquisition->widget()->setMinimumHeight(minimumHeight);
  w.resize(initial);
  w.selectPage(1); QCoreApplication::processEvents();
  auto *page=qobject_cast<QMainWindow *>(w.panelWidget(PanelId::Visualization));
  auto *model=page->findChild<QDockWidget *>("fosdDock0");
  QCOMPARE(page->tabifiedDockWidgets(model).size(),3);
  for(const auto panel:{PanelId::ModelPanel,PanelId::ScenePanel,PanelId::InfoPanel,PanelId::ReplayPanel}) {
   w.showPanel(panel); QCoreApplication::processEvents();
   auto *dock=w.panelWidget(panel)->parentWidget();
   while (dock && !qobject_cast<QDockWidget *>(dock))
    dock=dock->parentWidget();
   QVERIFY(dock); QCOMPARE(page->dockWidgetArea(static_cast<QDockWidget *>(dock)),Qt::LeftDockWidgetArea);
   QVERIFY(!dock->visibleRegion().isEmpty());
  }
  w.showPanel(PanelId::ModelPanel); QCoreApplication::processEvents();
  QVERIFY(w.renderHost()->width()>=qMin(400, page->width()));
  if (page->width() >= 900)
   QVERIFY(w.renderHost()->width()>page->width()*0.60);
  auto *vtk=w.renderHost()->surface()->findChild<QVTKOpenGLNativeWidget *>();
  QVERIFY(vtk); QTRY_COMPARE(vtk->size(),w.renderHost()->size());
  qInfo()<<"Startup window"<<initial<<"available screen"<<available.size()<<"VTK"<<vtk->size();
  w.resize(initial+QSize(32,0)); QCOMPARE(w.size(),initial+QSize(32,0));
  w.resize(initial); w.hide(); w.show(); QCoreApplication::processEvents();
  QCOMPARE(w.size(),initial);
 }
#ifdef Q_OS_WIN
 void interactiveResizeCoalescesRendering() {
  using namespace fosd::ui::classic;
  WorkbenchView w; w.resize(1500,1000); w.show();
  QVERIFY(QTest::qWaitForWindowExposed(&w));
  auto *connection=w.panelWidget(PanelId::Connection);
  connection->findChild<QTabWidget *>("tabWidget")->setCurrentIndex(0);
  auto *plot=connection->findChild<QCustomPlot *>("cplot_Spectrum");
  QVector<double> x(20000),y(20000);
  for(int i=0;i<x.size();++i) { x[i]=i*.001; y[i]=1550+qSin(x[i]); }
  plot->addGraph()->setData(x,y); plot->rescaleAxes(); plot->replot();
  QCoreApplication::processEvents();
  QSignalSpy renders(plot,&QCustomPlot::afterReplot);
  const auto original=w.size();
  auto burst=[&] {
   for(int i=1;i<=60;++i) w.resize(original+QSize(i,i/2));
   QCoreApplication::processEvents();
  };
  QElapsedTimer clock; clock.start(); burst();
  const auto baselineMs=clock.elapsed(); const int baseline=renders.count();
  QVERIFY(baseline>10);
  w.resize(original); QCoreApplication::processEvents(); renders.clear();
  const auto hwnd=reinterpret_cast<HWND>(w.winId());
  RECT bounds; GetWindowRect(hwnd,&bounds);
  SendMessage(hwnd,WM_SIZING,WMSZ_BOTTOMRIGHT,reinterpret_cast<LPARAM>(&bounds));
  clock.restart(); burst(); const auto throttledMs=clock.elapsed();
  const int during=renders.count();
  QVERIFY2(during<baseline/2,"Each native size change must not synchronously re-render the plot");
  // A timer frame must apply the latest size while the mouse is still held.
  const auto beforeFrame=plot->size();
  w.resize(w.size()+QSize(20,20)); QTest::qWait(80);
  QVERIFY(plot->size()!=beforeFrame);
  SendMessage(hwnd,WM_EXITSIZEMOVE,0,0);
  QVERIFY(w.layout()->isEnabled());
  QCOMPARE(w.layout()->geometry(),w.rect());
  QCOMPARE(plot->viewport(),plot->rect());
  const auto finalPlot=plot->size();
  w.resize(w.size()+QSize(20,20)); QCoreApplication::processEvents();
  QVERIFY(plot->size()!=finalPlot);
  QCOMPARE(plot->graph(0)->dataCount(),20000);
  // Cancellation must restore ordinary layout as well.
  SendMessage(hwnd,WM_SIZING,WMSZ_BOTTOMRIGHT,reinterpret_cast<LPARAM>(&bounds));
  SendMessage(hwnd,WM_CANCELMODE,0,0); QVERIFY(w.layout()->isEnabled());
  qInfo()<<"Resize burst: immediate"<<baseline<<"replots,"<<baselineMs<<"ms; coalesced"<<during<<"replots,"<<throttledMs<<"ms";
 }
 void framelessResizeHitTests() {
  using namespace fosd::ui::classic;
  WorkbenchView w; w.resize(1500,1000); w.show();
  QVERIFY(QTest::qWaitForWindowExposed(&w));
  const auto hwnd=reinterpret_cast<HWND>(w.winId());
  auto hit=[&](int x,int y) {
   RECT r; GetWindowRect(hwnd,&r);
   return SendMessage(hwnd,WM_NCHITTEST,0,MAKELPARAM(r.left+x,r.top+y));
  };
  RECT r; QVERIFY(GetWindowRect(hwnd,&r));
  const int right=r.right-r.left-2, bottom=r.bottom-r.top-2;
  QCOMPARE(hit(1,1),LRESULT(HTTOPLEFT));
  QCOMPARE(hit(right,1),LRESULT(HTTOPRIGHT));
  QCOMPARE(hit(1,bottom),LRESULT(HTBOTTOMLEFT));
  QCOMPARE(hit(right,bottom),LRESULT(HTBOTTOMRIGHT));
  QCOMPARE(hit(1,bottom/2),LRESULT(HTLEFT));
  QCOMPARE(hit(right,bottom/2),LRESULT(HTRIGHT));
  QCOMPARE(hit(right/2,1),LRESULT(HTTOP));
  QCOMPARE(hit(right/2,bottom),LRESULT(HTBOTTOM));
  QCOMPARE(hit(right/2,bottom/2),LRESULT(HTCLIENT));
  const int minWidth=w.minimumWidth();
  w.setFixedWidth(w.width());
  QVERIFY(hit(1,bottom/2)!=HTLEFT);
  w.setMinimumWidth(minWidth); w.setMaximumWidth(QWIDGETSIZE_MAX);
  const auto isResize=[](LRESULT code){ return code>=HTLEFT && code<=HTBOTTOMRIGHT; };
  w.showMaximized(); QCoreApplication::processEvents();
  QVERIFY(!isResize(hit(1,1)));
  w.showFullScreen(); QCoreApplication::processEvents();
  QVERIFY(!isResize(hit(1,1)));
 }
#endif
 void pairedThemes() {
  using namespace fosd::ui::classic;
  WorkbenchView w; w.resize(1500,1000); w.show();
  QVERIFY(QTest::qWaitForWindowExposed(&w));
  auto *connection=w.panelWidget(PanelId::Connection);
  auto *tabs=connection->findChild<QTabWidget *>("tabWidget");
  auto *nav=w.findChild<QPushButton *>("pbtn_JieTiaoYi");
  for (bool dark : {true, false, true}) {
   w.applyTheme(dark); QCoreApplication::processEvents();
   QCOMPARE(w.palette().color(QPalette::Window),QColor(dark ? "#171e2b" : "#f1f4f8"));
   QCOMPARE(connection->palette().color(QPalette::Text),QColor(dark ? "#e6edf7" : "#243247"));
   QVERIFY(nav->isChecked()); QVERIFY(nav->styleSheet().isEmpty());
   QVERIFY(tabs->styleSheet().isEmpty());
   QVERIFY(QFile::exists(dark ? ":/fosd-ui/icons/chevron-dark.svg" : ":/fosd-ui/icons/chevron-light.svg"));
   w.showPanel(PanelId::ChannelCalibration);
   auto *calibration=w.panelWidget(PanelId::ChannelCalibration);
   QCOMPARE(calibration->palette().color(QPalette::WindowText),w.palette().color(QPalette::WindowText));
   w.closePanel(PanelId::ChannelCalibration);
  }
 }
 void sceneAppearanceSelectionAndToolbar() {
  using namespace fosd; using namespace fosd::ui::classic;
  QTemporaryDir dir; qputenv("FOSD_CONFIG_FILE",dir.filePath("scene.ini").toUtf8());
  TestWindow w; w.resize(1600,1000); w.show(); w.selectPage(1);
  QVERIFY(QTest::qWaitForWindowExposed(&w));
  QVERIFY(w.model().setReconstructionMethod(Calculation::ReconstructionMethod::HyyIfe));
  auto *scene=w.panelWidget(PanelId::ScenePanel); auto *page=w.panelWidget(PanelId::Visualization);
  auto *status=page->findChild<QStatusBar *>("statusBar_SelectedPoint"); QVERIFY(status);
  QTRY_VERIFY(status->isVisible()); QVERIFY(status->currentMessage().contains(QString::fromUtf8("未选择")));
  auto *start=page->findChild<QAction *>("actionStart"); auto *pause=page->findChild<QAction *>("actionPause");
  auto *stop=page->findChild<QAction *>("actionStop"); auto *reset=page->findChild<QAction *>("actionReset");
  QTRY_VERIFY(!start->isEnabled()&&!pause->isEnabled()&&!stop->isEnabled()&&!reset->isEnabled());
  auto &view=w.model().visualization();
  auto *modelPanel=w.panelWidget(PanelId::ModelPanel);
  QVERIFY(modelPanel->findChild<QPushButton *>("pbtn_ModelLoad")->isEnabled());
  QVERIFY(!modelPanel->findChild<QPushButton *>("pbtn_ModelClear")->isEnabled());
  QVERIFY(!scene->findChild<QWidget *>("cbox_AxisAble")->isEnabled());
  QVERIFY(!scene->findChild<QWidget *>("cbox_GridAble")->isEnabled());
  QVERIFY(!scene->findChild<QWidget *>("pbtn_ModelColor")->isEnabled());
  QVERIFY(!modelPanel->findChild<QWidget *>("pbtn_ScalarSet")->isEnabled());
  QVERIFY(!w.panelWidget(PanelId::KeyPointEdit)->isEnabled());
  {
   VisualizationPresenter presenter(PanelId::ScenePanel,w.panelView(PanelId::ScenePanel),&w);
   presenter.setModel(&w.model()); QSignalSpy requests(&presenter,&PanelPresenter::actionFinished);
   presenter.execute("pbtn_ModelColor"); // Must not open a dialog.
   presenter.execute("cbox_AxisAble");
   ModelPanelPresenter modelPresenter(PanelId::ModelPanel,w.panelView(PanelId::ModelPanel),&w);
   modelPresenter.setModel(&w.model()); QSignalSpy modelRequests(&modelPresenter,&PanelPresenter::actionFinished);
   modelPresenter.execute("pbtn_ScalarSet");
   QTest::qWait(30); QCOMPARE(requests.count(),0); QCOMPARE(modelRequests.count(),0);
  }
  QSignalSpy failedLoad(&view,&visualization::VisualizationControl::errorOccurred);
  w.selectedFile=dir.filePath("missing.stl");
  modelPanel->findChild<QPushButton *>("pbtn_ModelLoad")->click();
  QTRY_COMPARE(failedLoad.count(),1);
  QVERIFY(!view.originalModel()); QVERIFY(!scene->isEnabled());
  // The restriction is frontend-only; backend environment APIs stay usable.
  view.showAxes(true); QVERIFY(view.axesSettings().visible); view.showAxes(false);
  const auto model=dir.filePath("model.stl"); QFile file(model); QVERIFY(file.open(QIODevice::WriteOnly));
  file.write("solid t\nfacet normal 0 0 1\nouter loop\nvertex 100 0 0\nvertex 700 50 0\nvertex 1300 0 0\nendloop\nendfacet\nendsolid t\n"); file.close();
  QSignalSpy accepted(&w.model().calculation(),&Calculation::CalculationControl::modelAccepted);
  QVERIFY(view.loadModel(model)); QTRY_COMPARE(accepted.count(),1);
  QTRY_VERIFY(scene->isEnabled());
  auto *keyCount=w.panelWidget(PanelId::InfoPanel)->findChild<QLabel *>("lab_NumKeyPoints");
  QVERIFY(keyCount); QTRY_COMPARE(keyCount->text(),QString("3"));
  const auto initialKeys=w.model().keyPoints();
  QVERIFY(w.model().setKeyPoints(initialKeys.mid(1))); QTRY_COMPARE(keyCount->text(),QString("2"));
  QVERIFY(w.model().setKeyPoints(initialKeys)); QTRY_COMPARE(keyCount->text(),QString("3"));
  QVERIFY(modelPanel->findChild<QPushButton *>("pbtn_ModelClear")->isEnabled());
  QVERIFY(modelPanel->findChild<QWidget *>("pbtn_ScalarSet")->isEnabled());
  QVERIFY(w.panelWidget(PanelId::KeyPointEdit)->isEnabled());
  QTRY_VERIFY(!start->isEnabled()&&!pause->isEnabled()&&!stop->isEnabled()&&reset->isEnabled());
  auto choose=[&](const char *name,const QColor &color,bool accept) {
   QTimer::singleShot(30,[color,accept] {
    auto *dialog=qobject_cast<QColorDialog *>(QApplication::activeModalWidget()); QVERIFY(dialog);
    dialog->setCurrentColor(color);
    if(accept)dialog->accept(); else dialog->reject();
   });
   scene->findChild<QPushButton *>(name)->click();
  };
  auto *mode=scene->findChild<QComboBox *>("cbox_BackgroundMode"); QVERIFY(mode);
  QTRY_VERIFY(!scene->findChild<QPushButton *>("pbtn_BackgroundTopColor")->isEnabled());
  choose("pbtn_BackgroundBottomColor",QColor("#17324d"),true);
  QTRY_COMPARE(scene->findChild<QPushButton *>("pbtn_BackgroundBottomColor")->text(),QString("#17324d"));
  QVERIFY(!view.backgroundSettings().gradient);
  const auto bottom=view.backgroundSettings().bottomColor;
  choose("pbtn_BackgroundBottomColor",Qt::red,false); QTest::qWait(50);
  QVERIFY(view.backgroundSettings().bottomColor==bottom);
  QTest::keyClick(mode,Qt::Key_End); QTRY_VERIFY(view.backgroundSettings().gradient);
  QTRY_VERIFY(scene->findChild<QPushButton *>("pbtn_BackgroundTopColor")->isEnabled());
  choose("pbtn_BackgroundTopColor",QColor("#86aed4"),true);
  QTRY_COMPARE(scene->findChild<QPushButton *>("pbtn_BackgroundTopColor")->text(),QString("#86aed4"));
  choose("pbtn_ModelColor",QColor("#d48528"),true);
  QTRY_COMPARE(scene->findChild<QPushButton *>("pbtn_ModelColor")->text(),QString("#d48528"));
  auto saved=view.modelColor(); QVERIFY(!view.setModelColor({{-1,0,0}})); QVERIFY(view.modelColor()==saved);
  visualization::VisualizationControl restored;
  QVERIFY(restored.modelColor()==saved); QVERIFY(restored.backgroundSettings().gradient);
  QVERIFY(restored.backgroundSettings().bottomColor==bottom);
  view.setExpectedModelRevision(7); view.setDeformationScale(2);
  QVERIFY(view.selectPoint(0).valid); QTRY_VERIFY(status->currentMessage().simplified().contains("ID: 0"));
  core::CalculationResult result; result.revision=1; result.modelRevision=7;
  for(auto id:view.originalModel()->keys())result.displacementMap.insert(id,{1,2,3});
  view.applyResult(std::make_shared<const core::CalculationResult>(result));
  QTRY_VERIFY(status->currentMessage().remove(' ').contains("(102.00,4.00,6.00)"));
  QVERIFY(status->currentMessage().remove(' ').contains("(100.00,0.00,0.00)"));
  const auto aligned=status->currentMessage();
  result.revision=2;
  for(auto id:view.originalModel()->keys())result.displacementMap[id]={-600.125,0,0};
  view.applyResult(std::make_shared<const core::CalculationResult>(result));
  QTRY_VERIFY(status->currentMessage().contains("-1100.25"));
  QCOMPARE(status->currentMessage().size(),aligned.size());
  QCOMPARE(status->currentMessage().indexOf(QString::fromUtf8("变形位置")),aligned.indexOf(QString::fromUtf8("变形位置")));
  QCOMPARE(QFontMetrics(status->font()).horizontalAdvance(status->currentMessage()),QFontMetrics(status->font()).horizontalAdvance(aligned));
  reset->trigger(); QTRY_VERIFY(status->currentMessage().remove(' ').contains(QString::fromUtf8("变形位置:(100.00,0.00,0.00)")));
  view.clearSelection(); QTRY_VERIFY(status->currentMessage().contains(QString::fromUtf8("未选择")));
  QCOMPARE(status->currentMessage().size(),aligned.size());
  w.panelWidget(PanelId::ModelPanel)->findChild<QPushButton *>("pbtn_ModelClear")->click();
  QTRY_VERIFY(!start->isEnabled()&&!pause->isEnabled()&&!stop->isEnabled()&&!reset->isEnabled());
  QTRY_VERIFY(!scene->isEnabled());
  QTRY_COMPARE(keyCount->text(),QString("0"));
  QVERIFY(!modelPanel->findChild<QWidget *>("pbtn_ScalarSet")->isEnabled());
  QVERIFY(!w.panelWidget(PanelId::KeyPointEdit)->isEnabled());
  QVERIFY(modelPanel->findChild<QPushButton *>("pbtn_ModelLoad")->isEnabled());
  QVERIFY(view.loadModel(model)); QTRY_COMPARE(accepted.count(),2); QTRY_VERIFY(scene->isEnabled());
  QVERIFY(scene->findChild<QPushButton *>("pbtn_BackgroundTopColor")->isEnabled()); // Gradient retained.
  QTest::keyClick(mode,Qt::Key_Home); QTRY_VERIFY(!view.backgroundSettings().gradient);
  QTRY_VERIFY(!scene->findChild<QPushButton *>("pbtn_BackgroundTopColor")->isEnabled());
  modelPanel->findChild<QPushButton *>("pbtn_ModelClear")->click(); QTRY_VERIFY(!scene->isEnabled());
  QVERIFY(view.loadModel(model)); QTRY_COMPARE(accepted.count(),3); QTRY_VERIFY(scene->isEnabled());
  QVERIFY(!scene->findChild<QPushButton *>("pbtn_BackgroundTopColor")->isEnabled()); // Solid retained.
  qunsetenv("FOSD_CONFIG_FILE");
 }
 void calibrationEntryFilteringAndAddressRefresh() {
  using namespace fosd; using namespace fosd::ui::classic;
  QTemporaryDir dir; qputenv("FOSD_CONFIG_FILE",dir.filePath("calibration.ini").toUtf8());
  Calculation::CalculationConfiguration initial; initial.strainCalibration.A=1;
  initial.strainCalibration.originalWavelength.assign(12,1550.);
  for(int i=0;i<12;++i){initial.channelCalibration.channelIndices.push_back(i);initial.channelCalibration.calibrationFactors.push_back(1.);}
  QString error; QVERIFY(config::ParameterStore().write(initial,true,&error));
  TestWindow w; w.resize(1360,900); w.show(); QVERIFY(QTest::qWaitForWindowExposed(&w)); QTest::qWait(180);
  QVERIFY(!w.model().state().fbgConfigured && !w.model().state().configurationPending);
  QVERIFY(w.model().setReconstructionMethod(Calculation::ReconstructionMethod::HyyIfe));
  QTRY_VERIFY(w.model().state().fbgConfigured);
  auto *panel=w.panelWidget(PanelId::Connection); auto *tabs=panel->findChild<QTabWidget *>("tabWidget");
  auto *filter=panel->findChild<QWidget *>("groupBox_select"); auto *wave=panel->findChild<QWidget *>("tab_guangpu");
  QVERIFY(wave->isAncestorOf(filter));
  tabs->setCurrentWidget(panel->findChild<QWidget *>("tab_udp")); QVERIFY(!filter->isVisible());
  auto *addresses=panel->findChild<QComboBox *>("cbox_LocakIP");
  addresses->addItem("192.0.2.123"); addresses->setCurrentIndex(addresses->findText("127.0.0.1"));
  QSignalSpy completed(w.presenter().panelPresenter(PanelId::Connection),&PanelPresenter::actionFinished);
  panel->findChild<QPushButton *>("pbtn_RefreshLocalAddress")->click();
  QCOMPARE(completed.count(),1);
  QCOMPARE(completed.first()[0].toString(),QString("pbtn_RefreshLocalAddress"));
  QVERIFY(completed.first()[1].toBool());
  QTRY_COMPARE(addresses->findText("192.0.2.123"),-1); QCOMPARE(addresses->currentText(),QString("127.0.0.1"));
  auto *calibration=w.panelWidget(PanelId::ChannelCalibration); QVERIFY(calibration);
  QCOMPARE(calibration->objectName(),QString("channlCalibration"));
  panel->findChild<QPushButton *>("pbtn_ChannelCalibration")->click(); QTRY_VERIFY(calibration->isVisible());
  auto *order=calibration->findChild<QLineEdit *>("edit_Sensor1Order");
  auto *factor=calibration->findChild<QLineEdit *>("edit_Sensor1Para"); QVERIFY(order && factor);
  for(int i=1;i<=12;++i) {
   auto *offset=calibration->findChild<QLineEdit *>(QString("edit_Sensor%1Offset").arg(i)); QVERIFY(offset);
   QTRY_COMPARE(offset->text(),QString("0")); // Legacy configurations have empty offsets.
   offset->setText(QString::number((i-6)*0.25));
  }
  auto *offset=calibration->findChild<QLineEdit *>("edit_Sensor1Offset");
  QTRY_COMPARE(order->text(),QString("1")); order->setText("2"); factor->setText("1.75");
  calibration->findChild<QLineEdit *>("edit_Sensor2Order")->setText("1");
  QSignalSpy accepted(&w.model().calculation(),&Calculation::CalculationControl::configurationAccepted);
  calibration->findChild<QPushButton *>("pbtn_SenerSet")->click(); QTRY_COMPARE(accepted.count(),1);
  Calculation::CalculationConfiguration saved; QVERIFY(config::ParameterStore().read(&saved,true,&error));
  QCOMPARE(saved.channelCalibration.channelIndices[0],1); QCOMPARE(saved.channelCalibration.calibrationFactors[0],1.75);
  QCOMPARE(saved.channelCalibration.calibrationOffsets.size(),size_t(12));
  for(int i=0;i<12;++i)QCOMPARE(saved.channelCalibration.calibrationOffsets[size_t(i)],(i-5)*0.25);
  for(const auto &invalid:{"bad","nan","inf","1e999",""}) {
   offset->setText(invalid); calibration->findChild<QPushButton *>("pbtn_SenerSet")->click(); QTest::qWait(60);
   QCOMPARE(accepted.count(),1);
   QVERIFY(config::ParameterStore().read(&saved,true,&error)); QCOMPARE(saved.channelCalibration.calibrationOffsets[0],-1.25);
  }
  offset->setText("-1.25");
  order->setText("99"); calibration->findChild<QPushButton *>("pbtn_SenerSet")->click(); QTest::qWait(100);
  QCOMPARE(accepted.count(),1); QVERIFY(config::ParameterStore().read(&saved,true,&error)); QCOMPARE(saved.channelCalibration.channelIndices[0],1);
  offset->setText("999");
  calibration->findChild<QPushButton *>("pbtn_SenerCancel")->click(); QTRY_VERIFY(!calibration->isVisible());
  panel->findChild<QPushButton *>("pbtn_ChannelCalibration")->click(); QTRY_COMPARE(order->text(),QString("2"));
  QTRY_COMPARE(offset->text(),QString("-1.25"));
  for(int i=1;i<=12;++i)
   QCOMPARE(calibration->findChild<QLineEdit *>(QString("edit_Sensor%1Offset").arg(i))->text().toDouble(),(i-6)*0.25);
  calibration->close();
  auto *methods=w.panelWidget(PanelId::Visualization)->findChild<QComboBox *>("cbox_ReconstructionMethod");
  QVERIFY(methods);
  methods->setCurrentIndex(2);
  QMetaObject::invokeMethod(methods, "activated", Q_ARG(int, 2));
  panel->findChild<QPushButton *>("pbtn_ChannelCalibration")->click();
  QTRY_VERIFY(calibration->isVisible());
  QTRY_VERIFY(!calibration->findChild<QLabel *>("label_Channel4")->isVisible());
  QVERIFY(calibration->findChild<QLabel *>("label_Channel3")->isVisible());
  calibration->close();
  tabs->setCurrentWidget(wave); QVERIFY(filter->isVisible());
  auto *selectAllBtn = panel->findChild<QPushButton *>("pbtn_SelectAllCH");
  QVERIFY(selectAllBtn);
  QCOMPARE(selectAllBtn->text(), QString::fromUtf8("全不选"));
  selectAllBtn->click(); // All checked -> uncheck all
  for(int i=1;i<=16;++i) QVERIFY(!panel->findChild<QCheckBox *>(QString("ckbox_CH%1").arg(i))->isChecked());
  QCOMPARE(selectAllBtn->text(), QString::fromUtf8("全选"));
  panel->findChild<QCheckBox *>("ckbox_CH1")->click(); // Only CH1 checked -> still shows 全选
  QCOMPARE(selectAllBtn->text(), QString::fromUtf8("全选"));
  selectAllBtn->click(); // At least one unchecked -> check all
  for(int i=1;i<=16;++i) QVERIFY(panel->findChild<QCheckBox *>(QString("ckbox_CH%1").arg(i))->isChecked());
  QCOMPARE(selectAllBtn->text(), QString::fromUtf8("全不选"));
  for(int i=1;i<=16;++i)panel->findChild<QCheckBox *>(QString("ckbox_CH%1").arg(i))->setChecked(i==16);
  panel->findChild<QPushButton *>("pbtn_SelectCH")->click();
  w.model().protocol().parseFrame(communication::Channel::Udp,jcs(0));
  auto *plot=panel->findChild<QCustomPlot *>("cplot_Spectrum"); QTRY_COMPARE(plot->graphCount(),6);
  for(int i=0;i<plot->graphCount();++i)QVERIFY(plot->graph(i)->name().startsWith("CH16_"));
  auto *table=panel->findChild<QTableView *>("tablev_Wavelength"); QVERIFY(table);
  QTRY_COMPARE(table->model()->rowCount(),12); // Curve filtering never filters the raw wavelength table.
  w.findChild<QPushButton *>("pbtn_3DPlot")->click(); QTest::qWait(50);
  w.findChild<QPushButton *>("pbtn_JieTiaoYi")->click(); QTRY_VERIFY(panel->isVisible());
  qunsetenv("FOSD_CONFIG_FILE");
 }
 void storageConfigurationAutoNameAndLocking() {
  using namespace fosd; using namespace fosd::ui::classic; using namespace communication;
  QTemporaryDir dir; qputenv("FOSD_CONFIG_FILE",dir.filePath("storage-ui.ini").toUtf8());
  TestWindow w;
  auto *panel=w.panelWidget(PanelId::Connection);
  auto *format=panel->findChild<QComboBox *>("cbox_SaveFormat");
  auto *wl=panel->findChild<QCheckBox *>("ckbox_SaveWavelength");
  auto *cal=panel->findChild<QCheckBox *>("ckbox_SaveCalibrated");
  auto *disp=panel->findChild<QCheckBox *>("ckbox_SaveDisplacement");
  auto *imu=panel->findChild<QCheckBox *>("ckbox_SaveImu");
  auto *autoName=panel->findChild<QCheckBox *>("ckbox_SaveAutoName");
  auto *pathEdit=panel->findChild<QLineEdit *>("edit_SavePath");
  auto *browse=panel->findChild<QPushButton *>("pbtn_BrowseSavePath");
  auto *saveBtn=panel->findChild<QPushButton *>("pbtn_SaveDynamic");
  QVERIFY(format && wl && cal && disp && imu && autoName && pathEdit && browse && saveBtn);

  // 1. Defaults: auto-name checked, desktop directory, all 4 data types enabled.
  QVERIFY(autoName->isChecked());
  QTRY_COMPARE(pathEdit->text(), application::WorkbenchModel::defaultDesktopDirectory());
  QVERIFY(wl->isChecked() && cal->isChecked() && disp->isChecked() && imu->isChecked());

  // 2. Disabling all 4 types disables saving and rejects backend start.
  wl->click(); cal->click(); disp->click(); imu->click();
  QVERIFY(!saveBtn->isEnabled());
  QString error;
  QVERIFY(!w.model().setRecording(true, QString(), &error));
  wl->click(); // Wavelength only
  QVERIFY(saveBtn->isEnabled());

  // 3. Auto-named timestamp file in configured temp directory + UI/backend lock while writing.
  pathEdit->setText(dir.path());
  emit pathEdit->editingFinished();
  QSignalSpy started(&w.model().calculation().storage(), &storage::StorageControl::started);
  saveBtn->click();
  QTRY_COMPARE(started.count(), 1);
  const QString autoPath = w.model().state().recordingPath;
  QVERIFY(QRegularExpression("fosd_data_\\d{8}_\\d{6}\\.csv$").match(autoPath).hasMatch());
  QVERIFY(!format->isEnabled() && !wl->isEnabled() && !cal->isEnabled() && !disp->isEnabled() &&
          !imu->isEnabled() && !autoName->isEnabled() && !pathEdit->isEnabled() &&
          !browse->isEnabled());
  auto prefs = w.model().storagePreferences();
  prefs.format = storage::StorageFormat::SQLite;
  QVERIFY(!w.model().setStoragePreferences(prefs, &error));

  // Check live progress after a single successful write with no next frame.
  auto *recordingState=panel->findChild<QLabel *>("label_RecordingRuntimeState");
  auto *fileSize=panel->findChild<QLabel *>("label_RecordingFileSize");
  auto *rows=panel->findChild<QLabel *>("label_RecordingRows");
  QVERIFY(recordingState && fileSize && rows);
  QTRY_COMPARE(recordingState->text(), QString::fromUtf8("等待首批数据"));
  QCOMPARE(fileSize->toolTip(), autoPath);
  w.model().protocol().parseFrame(Channel::Udp, jcs(0.01f), {});
  QTRY_COMPARE(rows->text(), QString::fromUtf8("12 行"));
  QCOMPARE(recordingState->text(), QString::fromUtf8("正在记录"));
  QCOMPARE(fileSize->text(), QLocale().formattedDataSize(QFileInfo(autoPath).size(), 1));
  saveBtn->click();
  QTRY_VERIFY(!saveBtn->isChecked());
  QVERIFY(format->isEnabled() && wl->isEnabled() && autoName->isEnabled() && browse->isEnabled());
  QFile csvFile(autoPath);
  QVERIFY(csvFile.open(QIODevice::ReadOnly));
  const QByteArray content = csvFile.readAll();
  QVERIFY(content.contains("wavelength"));
  QVERIFY(!content.contains("calibrated_hardware"));
  QCOMPARE(recordingState->text(), QString::fromUtf8("记录已结束"));
  QCOMPARE(rows->text(), QString::fromUtf8("12 行"));
  QCOMPARE(fileSize->text(), QLocale().formattedDataSize(QFileInfo(autoPath).size(), 1));

  // Manual output handles an empty selection as a cancellation.
  prefs.autoName = false;
  prefs.customFilePath.clear();
  QVERIFY(w.model().setStoragePreferences(prefs, &error));
  saveBtn->click();
  QVERIFY(!saveBtn->isChecked());
  QCOMPARE(started.count(), 1);
  w.selectedFile = dir.filePath("invalid.extension");
  saveBtn->click();
  QVERIFY(!saveBtn->isChecked());
  QCOMPARE(started.count(), 1);

  const QString sqlitePath = dir.filePath("capture.sqlite");
  QVERIFY(w.model().setRecording(true, sqlitePath));
  QTRY_COMPARE(started.count(), 2);
  QCOMPARE(rows->text(), QString::fromUtf8("0 行"));
  w.model().protocol().parseFrame(Channel::Udp, jcs(0.02f), {});
  QTRY_COMPARE(rows->text(), QString::fromUtf8("12 行"));
  QCOMPARE(fileSize->text(), QLocale().formattedDataSize(QFileInfo(sqlitePath).size(), 1));
  QVERIFY(w.model().setRecording(false, QString()));
  QTRY_COMPARE(recordingState->text(), QString::fromUtf8("记录已结束"));

  QVERIFY(QDir(dir.path()).mkdir("blocked.csv"));
  QVERIFY(w.model().setRecording(true, dir.filePath("blocked.csv")));
  QTRY_COMPARE(recordingState->text(), QString::fromUtf8("记录失败"));
  QVERIFY(!w.model().state().recordingError.isEmpty());
  QCOMPARE(recordingState->toolTip(), w.model().state().recordingError);
  QCOMPARE(fileSize->text(), QStringLiteral("--"));
  qunsetenv("FOSD_CONFIG_FILE");
 }
 void dataSourceSwitchIsolatesSerialAndNetwork() {
  using namespace fosd; using namespace fosd::ui::classic; using namespace communication;
  QTemporaryDir dir; qputenv("FOSD_CONFIG_FILE",dir.filePath("datasource.ini").toUtf8());
  TestWindow w;
  auto *panel=w.panelWidget(PanelId::Connection);
  auto *sourceSwitch=panel->findChild<SwitchControl *>("switch_DataSource");
  auto *table=panel->findChild<QTableView *>("tablev_Wavelength");
  auto *serialLog=panel->findChild<QPlainTextEdit *>("ptedit_SerialRec");
  QVERIFY(sourceSwitch && table && serialLog);
  QVERIFY(!sourceSwitch->isToggled());
  QCOMPARE(w.model().wavelengthSource(), protocol::WavelengthSource::Network);

  // In Network mode, serial wavelength frame is ignored; UDP frame is accepted.
  const QByteArray serialPkt="CH0_S0=1541.000000\nCH0_S1=1544.000000\nCH0_S2=1547.000000";
  w.model().protocol().parseFrame(Channel::Serial, serialPkt, {});
  QTRY_VERIFY(serialLog->toPlainText().contains(QString::fromUtf8("已忽略")));
  QVERIFY(!w.model().frame());

  w.model().protocol().parseFrame(Channel::Udp, jcs(0.01f), {});
  QTRY_VERIFY(w.model().frame());
  QCOMPARE(w.model().frame()->source.transport, core::TransportKind::Udp);

  // Toggle SwitchControl -> Serial mode: UDP is ignored, Serial is accepted & drives table/curve.
  sourceSwitch->setToggle(true);
  emit sourceSwitch->toggled(true);
  QTRY_COMPARE(w.model().wavelengthSource(), protocol::WavelengthSource::Serial);
  QVERIFY(!w.model().frame());

  w.model().protocol().parseFrame(Channel::Udp, jcs(0.02f), {});
  QTest::qWait(50);
  QVERIFY(!w.model().frame());

  w.model().protocol().parseFrame(Channel::Serial, serialPkt, {});
  QTRY_VERIFY(w.model().frame());
  QCOMPARE(w.model().frame()->source.transport, core::TransportKind::Serial);
  QTRY_VERIFY(table->model());
  QTRY_COMPARE(table->model()->rowCount(), 3);
  qunsetenv("FOSD_CONFIG_FILE");
 }
 void coloredTrafficLogs() {
  using namespace fosd; using namespace fosd::ui::classic; using namespace communication;
  QTemporaryDir dir; qputenv("FOSD_CONFIG_FILE",dir.filePath("traffic.ini").toUtf8());
  SerialConfig serialConfig; serialConfig.portName="COM42"; QString error;
  QVERIFY(config::ParameterStore().write(serialConfig,true,&error));
  TestWindow w; w.applyTheme(false); w.resize(1360,900); w.show(); QVERIFY(QTest::qWaitForWindowExposed(&w)); QTest::qWait(150);
  auto *panel=w.panelWidget(PanelId::Connection); auto &transport=w.model().protocol().communication();
  auto *serial=panel->findChild<QPlainTextEdit *>("ptedit_SerialRec");
  auto *udp=panel->findChild<QPlainTextEdit *>("ptedit_UdpRec");
  auto *tcp=panel->findChild<QPlainTextEdit *>("ptedit_TcpRec");
  emit transport.rawDataReceived(Channel::Serial,"serial reply\r\n",{});
  const QByteArray serialOut("serial out\r\n"); const Endpoint none;
  QVERIFY(QMetaObject::invokeMethod(w.presenter().panelPresenter(PanelId::Connection),"rawSent",Qt::DirectConnection,
      Q_ARG(fosd::communication::Channel,Channel::Serial),Q_ARG(QByteArray,serialOut),Q_ARG(fosd::communication::Endpoint,none)));
  QTRY_VERIFY(serial->toPlainText().contains("serial out\\r\\n"));
  QVERIFY(serial->toPlainText().contains("COM42 @115200"));
  QUdpSocket remote; QVERIFY(remote.bind(QHostAddress(QHostAddress::LocalHost),quint16(0)));
  QUdpSocket reserve; QVERIFY(reserve.bind(QHostAddress(QHostAddress::LocalHost),quint16(0)));
  const quint16 localPort=reserve.localPort(); reserve.close();
  UdpConfig udpConfig; udpConfig.bindAddress=QHostAddress::LocalHost; udpConfig.localPort=localPort;
  udpConfig.defaultPeer.address=QHostAddress::LocalHost; udpConfig.defaultPeer.port=remote.localPort();
  QSignalSpy state(&transport,&ConnectControl::stateChanged); transport.openUdp(udpConfig); QTRY_VERIFY(!state.isEmpty());
  QTest::keyClick(panel->findChild<QComboBox *>("cbox_UdpDisplayMode"),Qt::Key_End);
  const QByteArray udpReply("udp reply\r\n"); QCOMPARE(remote.writeDatagram(udpReply,QHostAddress::LocalHost,localPort),qint64(udpReply.size()));
  QTRY_VERIFY(udp->toPlainText().contains("udp reply\\r\\n"));
  transport.send(Channel::Udp,"udp out\r\n",udpConfig.defaultPeer);
  QTRY_VERIFY(remote.hasPendingDatagrams()); QByteArray datagram(int(remote.pendingDatagramSize()),'\0'); remote.readDatagram(datagram.data(),datagram.size());
  QCOMPARE(datagram,QByteArray("udp out\r\n")); QTRY_VERIFY(udp->toPlainText().contains("udp out\\r\\n"));
  QVERIFY(udp->toPlainText().contains(QString::number(localPort))); QVERIFY(udp->toPlainText().contains(QString::number(remote.localPort())));
  QTcpServer server; QVERIFY(server.listen(QHostAddress::LocalHost,0));
  TcpConfig tcpConfig; tcpConfig.host="127.0.0.1"; tcpConfig.port=server.serverPort(); transport.openTcp(tcpConfig);
  QTRY_VERIFY(server.hasPendingConnections()); QScopedPointer<QTcpSocket> peer(server.nextPendingConnection());
  QTest::keyClick(panel->findChild<QComboBox *>("cbox_TcpDisplayMode"),Qt::Key_End);
  peer->write("tcp reply\r\n"); peer->flush(); QTRY_VERIFY(tcp->toPlainText().contains("tcp reply\\r\\n"));
  transport.send(Channel::Tcp,"tcp out\r\n"); QTRY_VERIFY(peer->bytesAvailable()>0);
  QCOMPARE(peer->readAll(),QByteArray("tcp out\r\n")); QTRY_VERIFY(tcp->toPlainText().contains("tcp out\\r\\n"));
  QVERIFY(tcp->toPlainText().contains(QString::number(server.serverPort())));
  auto checkColors=[](QPlainTextEdit *log,bool dark) {
   bool rx=false,tx=false;
   for(auto block=log->document()->begin();block.isValid();block=block.next()) {
    const int kind=block.userState(); if(kind!=1 && kind!=2)continue;
    const QColor expectedMeta(kind==2 ? (dark?"#7aa2cf":"#4b6b94") : (dark?"#849cb5":"#5c6f84"));
    const QColor expectedData(kind==2 ? (dark?"#73b7ff":"#1d4ed8") : (dark?"#63df91":"#15803d"));
    const int sep=block.text().indexOf(QChar(0x2028));
    if(sep<0)return false;
    bool sawMeta=false, sawData=false;
    for(auto it=block.begin();!it.atEnd();++it) {
     const auto fragment=it.fragment();
     const int rel=fragment.position()-block.position();
     if(rel<sep) {
      if(fragment.charFormat().foreground().color()!=expectedMeta)return false;
      if(fragment.charFormat().fontWeight()!=QFont::Normal)return false;
      sawMeta=true;
     } else if(rel>sep) {
      if(fragment.charFormat().foreground().color()!=expectedData)return false;
      if(fragment.charFormat().fontWeight()!=QFont::Bold)return false;
      if(fragment.charFormat().fontPointSize()<=block.begin().fragment().charFormat().fontPointSize())return false;
      sawData=true;
     }
    }
    if(!sawMeta||!sawData)return false;
    rx|=kind==1;tx|=kind==2;
   }
   return rx&&tx;
  };
  for(auto *log:{serial,udp,tcp}) {
   QVERIFY(checkColors(log,false)); QVERIFY(log->document()->blockCount()>=2);
   QCOMPARE(log->toPlainText().split('\n').size(), log->document()->blockCount()*2);
   for(auto block=log->document()->begin();block.isValid();block=block.next()) {
    const auto lines=block.text().split(QChar(0x2028));
    QCOMPARE(lines.size(),2); QVERIFY(lines[0].startsWith('['));
    QVERIFY(!lines[0].contains(QString::fromUtf8("预览")));
    QVERIFY(lines[1].contains(QString::fromUtf8("预览UTF-8：")));
   }
   QVERIFY(QRegularExpression("\\[\\d{4}-\\d{2}-\\d{2} \\d{2}:\\d{2}:\\d{2}\\.\\d{3}\\]").match(log->toPlainText()).hasMatch());
  }
  auto *tabs=panel->findChild<QTabWidget *>("tabWidget"); tabs->setCurrentWidget(panel->findChild<QWidget *>("tab_tcp"));
  w.applyTheme(true); for(auto *log:{serial,udp,tcp})QVERIFY(checkColors(log,true));
  w.applyTheme(false);
  QVERIFY(!w.presenter().findChild<QTimer *>("receiveLogCleanupTimer"));
  qunsetenv("FOSD_CONFIG_FILE");
 }
 void connectionModesAndSpectrum() {
  using namespace fosd; using namespace fosd::ui::classic;
  QTemporaryDir dir; qputenv("FOSD_CONFIG_FILE",dir.filePath("interface.ini").toUtf8());
  TestWindow w; w.resize(1360,900); w.show(); QVERIFY(QTest::qWaitForWindowExposed(&w)); QTest::qWait(150);
  auto *panel=w.panelWidget(PanelId::Connection); auto *view=w.panelView(PanelId::Connection);
  auto *mode=panel->findChild<QComboBox *>("cbox_CommuteChoose"); QVERIFY(mode); QCOMPARE(mode->count(),3);
  QCOMPARE(mode->itemText(1), QStringLiteral("TCP Server"));
  QCOMPARE(mode->itemText(2), QStringLiteral("TCP Client"));
  QTest::keyClick(mode,Qt::Key_End);
  QTRY_VERIFY(!panel->findChild<QLineEdit *>("edit_LocalPort")->isEnabled());
  QVERIFY(panel->findChild<QLineEdit *>("edit_TargetPort")->isEnabled());
  QTest::keyClick(mode,Qt::Key_Up);
  QTRY_VERIFY(panel->findChild<QLineEdit *>("edit_LocalPort")->isEnabled());
  QVERIFY(!panel->findChild<QLineEdit *>("edit_TargetPort")->isEnabled());
  QTest::keyClick(mode,Qt::Key_Home);
  QTRY_VERIFY(panel->findChild<QLineEdit *>("edit_TargetPort")->isEnabled());
  QCOMPARE(panel->findChild<QPushButton *>("pbtn_RefreshSerial")->text(),QString::fromUtf8("刷新"));
  auto *tabs=panel->findChild<QTabWidget *>("tabWidget"); tabs->setCurrentWidget(panel->findChild<QWidget *>("tab_guangpu"));
  auto *plot=panel->findChild<QCustomPlot *>("cplot_Spectrum"); QVERIFY(plot);
  auto *follow=panel->findChild<QCheckBox *>("ckbox_SpectrumAutoRange");
  auto update=[&](const QVariantList &samples) {view->applyFields({{"cplot_Spectrum",QVariantMap{{"series",QVariantList{
    QVariantMap{{"name","CH1_1"},{"samples",samples}}}}}}});};
  const QVariantList samples{QVariantList{0.,1550.},QVariantList{1.,1550.5},QVariantList{2.,1551.}};
  update(samples); plot->replot(); QTest::qWait(50);
  QVERIFY(plot->interactions().testFlag(QCP::iRangeDrag)); QVERIFY(plot->interactions().testFlag(QCP::iRangeZoom));
  QVERIFY(plot->interactions().testFlag(QCP::iSelectPlottables));
  const QPoint point(qRound(plot->xAxis->coordToPixel(1)),qRound(plot->yAxis->coordToPixel(1550.5)));
  QTest::mouseClick(plot,Qt::LeftButton,Qt::NoModifier,point);
  QTRY_VERIFY(panel->findChild<QLabel *>("lab_SpectrumPointValue")->text().contains("1550.500000"));
  QVERIFY(!follow->isChecked());
  plot->xAxis->setRange(.5,1.5); const auto range=plot->xAxis->range();
  auto more=samples; more.append(QVariant(QVariantList{3.,1552.})); update(more);
  QCOMPARE(plot->xAxis->range().lower,range.lower); QCOMPARE(plot->xAxis->range().upper,range.upper);
  // Unknown presentation fields must preserve the active multi-series curve and viewport.
  view->applyFields({{"cplot_Spectrum",QVariantMap{{"unsupported",true}}}});
  QCOMPARE(plot->graphCount(),1); QCOMPARE(plot->graph(0)->dataCount(),4);
  QCOMPARE(plot->graph(0)->name(),QString("CH1_1"));
  QCOMPARE(plot->xAxis->range().lower,range.lower); QCOMPARE(plot->xAxis->range().upper,range.upper);
  QVERIFY(panel->findChild<QLabel *>("lab_SpectrumPointValue")->text().contains("1550.500000"));
  const QPoint dragStart=plot->axisRect()->rect().center();
  QTest::mousePress(plot,Qt::LeftButton,Qt::NoModifier,dragStart);
  QMouseEvent drag(QEvent::MouseMove,QPointF(dragStart+QPoint(40,20)),Qt::NoButton,Qt::LeftButton,Qt::NoModifier);
  QApplication::sendEvent(plot,&drag);
  QTest::mouseRelease(plot,Qt::LeftButton,Qt::NoModifier,dragStart+QPoint(40,20));
  QVERIFY(!qFuzzyCompare(plot->xAxis->range().lower,range.lower));
  const double widthBefore=plot->xAxis->range().size();
  QWheelEvent wheel(QPointF(dragStart),QPointF(plot->mapToGlobal(dragStart)),QPoint(),QPoint(0,120),Qt::NoButton,Qt::NoModifier,Qt::NoScrollPhase,false);
  QApplication::sendEvent(plot,&wheel);
  QVERIFY(plot->xAxis->range().size()<widthBefore);
  w.applyTheme(true); QCOMPARE(plot->axisRect()->backgroundBrush().color(),QColor("#182231"));
  QCOMPARE(plot->xAxis->tickLabelColor(),QColor("#b1bfd2"));
  w.applyTheme(false); QCOMPARE(plot->axisRect()->backgroundBrush().color(),QColor("#ffffff"));
  panel->findChild<QPushButton *>("pbtn_SpectrumReset")->click();
  QVERIFY(follow->isChecked()); QVERIFY(plot->xAxis->range().upper>=3.);
  w.selectedFile=dir.filePath("spectrum-export.png");
  panel->findChild<QPushButton *>("pbtn_SaveSpectrum")->click();
  QVERIFY(QFileInfo(w.selectedFile).size()>0);
  QVERIFY(!QImage(w.selectedFile).isNull());
  QCOMPARE(plot->graph(0)->dataCount(),4);
  qunsetenv("FOSD_CONFIG_FILE");
 }
 void serialQuickCommandsAndCrlf() {
  using namespace fosd; using namespace fosd::ui::classic;
  QTemporaryDir dir;
  qputenv("FOSD_CONFIG_FILE", dir.filePath("commands.ini").toUtf8());
  TestWindow w;
  QTest::qWait(100); // Apply initial configuration before editing commands.
  auto *panel = w.panelWidget(PanelId::Connection);
  auto &transport = w.model().protocol().communication();
  // Observe the exact bytes submitted to the transport without physical serial I/O.
  disconnect(&transport, &communication::ConnectControl::requestSend, nullptr, nullptr);
  QSignalSpy sent(&transport, &communication::ConnectControl::requestSend);
  auto *first = panel->findChild<QLineEdit *>("edit_SerialCommand0");
  QVERIFY(first); QCOMPARE(first->text(), QString("udp"));
  panel->findChild<QPushButton *>("pbtn_SerialCommand0")->click();
  QTest::qWait(100); QCOMPARE(sent.count(), 0); // Closed serial must not send.
  emit transport.stateChanged(communication::Channel::Serial, communication::ConnectionState::Connected);
  for (int i = 0; i < 10; ++i) {
   auto *edit = panel->findChild<QLineEdit *>(QString("edit_SerialCommand%1").arg(i));
   auto *button = panel->findChild<QPushButton *>(QString("pbtn_SerialCommand%1").arg(i));
   QVERIFY(edit && button);
   const QString command = QString::fromUtf8("指令%1").arg(i);
   edit->setText(command);
   button->click();
   QTRY_COMPARE(sent.count(), i + 1);
   QCOMPARE(qvariant_cast<communication::Channel>(sent.last()[0]), communication::Channel::Serial);
   QCOMPARE(sent.last()[1].toByteArray(), command.toUtf8() + "\r\n");
  }
  // Editing alone saves a slot, including an intentionally blank value.
  first->setText(QString::fromUtf8("编辑后保存"));
  QVERIFY(QMetaObject::invokeMethod(first, "editingFinished"));
  auto *blank = panel->findChild<QLineEdit *>("edit_SerialCommand4");
  blank->clear(); panel->findChild<QPushButton *>("pbtn_SerialCommand4")->click();
  QTest::qWait(100); QCOMPARE(sent.count(), 10);
  auto *manual = panel->findChild<QPlainTextEdit *>("ptedit_SerialSend");
  for (const auto &command : QStringList{"reset", "reset\n", "reset\r\n", "reset\n\n"}) {
   const int count = sent.count();
   manual->setPlainText(command);
   panel->findChild<QPushButton *>("pbtn_SerialSend")->click();
   QTRY_COMPARE(sent.count(), count + 1);
   QCOMPARE(sent.last()[1].toByteArray(), QByteArray("reset\r\n"));
  }
  {
   TestWindow restored;
   auto *connection = restored.panelWidget(PanelId::Connection);
   QTRY_COMPARE(connection->findChild<QLineEdit *>("edit_SerialCommand0")->text(), QString::fromUtf8("编辑后保存"));
   QCOMPARE(connection->findChild<QLineEdit *>("edit_SerialCommand4")->text(), QString());
   QCOMPARE(connection->findChild<QLineEdit *>("edit_SerialCommand9")->text(), QString::fromUtf8("指令9"));
  }
  qunsetenv("FOSD_CONFIG_FILE");
 }
 void receiveDisplayModes() {
  using namespace fosd; using namespace fosd::ui::classic;
  QTemporaryDir dir;
  qputenv("FOSD_CONFIG_FILE", dir.filePath("display.ini").toUtf8());
  TestWindow w;
  auto *panel = w.panelWidget(PanelId::Connection);
  auto *serialMode = panel->findChild<QComboBox *>("cbox_SerialDisplayMode");
  auto *udpMode = panel->findChild<QComboBox *>("cbox_UdpDisplayMode");
  auto *serialText = panel->findChild<QPlainTextEdit *>("ptedit_SerialRec");
  auto *udpText = panel->findChild<QPlainTextEdit *>("ptedit_UdpRec");
  QVERIFY(serialMode && udpMode && serialText && udpText);
  QCOMPARE(serialMode->currentIndex(), 1);
  QCOMPARE(udpMode->currentIndex(), 0);
  QVERIFY(serialText->isReadOnly()); QVERIFY(udpText->isReadOnly());
  auto &transport = w.model().protocol().communication();
  const QByteArray bytes = QString::fromUtf8("中文 AB\r\n").toUtf8();
  // Serial reads may split a UTF-8 character across callbacks.
  emit transport.rawDataReceived(communication::Channel::Serial, bytes.left(1), {});
  emit transport.rawDataReceived(communication::Channel::Serial, bytes.mid(1), {});
  emit transport.rawDataReceived(communication::Channel::Udp, bytes, {});
  communication::DecoderError invalid;
  invalid.channel = communication::Channel::Udp;
  invalid.message = "not a protocol frame";
  emit transport.decoderErrorOccurred(invalid);
  const QString hex = QString::fromLatin1(bytes.toHex(' ').toUpper());
  const QString plain = QString::fromUtf8("中文 AB\\r\\n");
  QTRY_VERIFY(serialText->toPlainText().contains(plain));
  QTRY_VERIFY(udpText->toPlainText().contains(hex));
  QTest::keyClick(serialMode, Qt::Key_Home);
  QTRY_VERIFY(serialText->toPlainText().contains(QString::fromLatin1(bytes.mid(1).toHex(' ').toUpper())));
  QTest::keyClick(udpMode, Qt::Key_End);
  QTRY_VERIFY(udpText->toPlainText().contains(QString::fromUtf8("预览UTF-8：中文 AB\\r\\n")));
  const QString udpLog = udpText->toPlainText();
  const QByteArray binary = QByteArray::fromHex("00ff");
  emit transport.rawDataReceived(communication::Channel::Serial, binary, {});
  QTRY_VERIFY(serialText->toPlainText().contains("00 FF"));
  QTest::keyClick(serialMode, Qt::Key_End);
  QTest::qWait(150);
  QTest::keyClick(serialMode, Qt::Key_Home);
  QTRY_VERIFY(serialText->toPlainText().contains("00 FF"));
  // Each channel keeps its own mode and receive history.
  QCOMPARE(udpText->toPlainText(), udpLog);
  panel->findChild<QPushButton *>("pbtn_SerialClear")->click();
  QTRY_VERIFY(serialText->toPlainText().isEmpty());
  QTest::keyClick(serialMode, Qt::Key_End);
  QTest::qWait(150);
  QVERIFY(serialText->toPlainText().isEmpty());
  QCOMPARE(udpText->toPlainText(), udpLog);
  emit transport.rawDataReceived(communication::Channel::Serial, QByteArray(70000, 'A'), {});
  QTRY_VERIFY(serialText->toPlainText().contains("70000 B"));
  QVERIFY(!serialText->toPlainText().contains(QString(65,'A')));
  QVERIFY(serialText->toPlainText().size()<1000);
  qunsetenv("FOSD_CONFIG_FILE");
 }
 void udpPacketSummaryAndCleanup() {
  using namespace fosd; using namespace fosd::ui::classic;
  QTemporaryDir dir;
  qputenv("FOSD_CONFIG_FILE", dir.filePath("udp-log.ini").toUtf8());
  TestWindow w;
  auto *panel = w.panelWidget(PanelId::Connection);
  auto *log = panel->findChild<QPlainTextEdit *>("ptedit_UdpRec");
  auto *serial = panel->findChild<QPlainTextEdit *>("ptedit_SerialRec");
  QVERIFY(log && serial);
  QCOMPARE(log->maximumBlockCount(), 200);
  QVERIFY(!log->isUndoRedoEnabled());
  QUdpSocket reserve;
  QVERIFY(reserve.bind(QHostAddress(QHostAddress::LocalHost), quint16(0)));
  const quint16 port = reserve.localPort(); reserve.close();
  auto &runtime = w.model();
  auto &transport = runtime.protocol().communication();
  QSignalSpy state(&transport, &communication::ConnectControl::stateChanged);
  communication::UdpConfig config;
  config.bindAddress = QHostAddress::LocalHost; config.localPort = port;
  transport.openUdp(config);
  QTRY_VERIFY(!state.isEmpty());
  QUdpSocket sender;
  const QByteArray packet = QByteArray::fromHex("5aa5010102007856341201020000c03f10ff000010c0");
  QCOMPARE(sender.writeDatagram(packet, QHostAddress::LocalHost, port), qint64(packet.size()));
  QTRY_VERIFY(log->toPlainText().contains("mp.wavelength"));
  auto contents = log->toPlainText();
  // Expected UTF-8 bytes are independent of MSVC's source/literal conversion.
  QVERIFY(contents.contains(QString::fromUtf8("\xE7\xB4\xAF\xE8\xAE\xA1=1")));
  QVERIFY(contents.contains("127.0.0.1:"));
  QVERIFY(contents.contains(QString::fromUtf8("序号=305419896")));
  QVERIFY(contents.contains(QString::fromUtf8("记录=2")));
  QVERIFY(contents.contains("CH1/2 1.5 nm"));
  QVERIFY(contents.contains("22 B"));
  const auto frameLines=contents.split('\n'); QCOMPARE(frameLines.size(),2);
  QVERIFY(frameLines[0].contains("22 B")); QVERIFY(!frameLines[0].contains("mp.wavelength"));
  QVERIFY(frameLines[1].contains("mp.wavelength"));
  QVERIFY(QRegularExpression("\\[\\d{4}-\\d{2}-\\d{2} \\d{2}:\\d{2}:\\d{2}\\.\\d{3}\\]").match(contents).hasMatch());
  QVERIFY(!contents.contains("5A A5"));
  QVERIFY(serial->toPlainText().isEmpty());
  auto *rawHex=panel->findChild<QCheckBox *>("ckbox_UdpRawHex"); QVERIFY(rawHex);
  rawHex->click();
  QTRY_VERIFY(log->toPlainText().endsWith(QString::fromLatin1(packet.toHex(' ').toUpper())));
  QVERIFY(log->toPlainText().contains("mp.wavelength"));
  QCOMPARE(log->document()->blockCount(),1);
  QCOMPARE(log->document()->begin().text().split(QChar(0x2028)).size(),3);
  QByteArray fullPacket=packet.left(10); fullPacket[4]=12; fullPacket[5]=0;
  for(int i=0;i<12;++i) fullPacket+=QByteArray::fromHex("01020000c03f");
  QCOMPARE(fullPacket.size(),82);
  QCOMPARE(sender.writeDatagram(fullPacket,QHostAddress::LocalHost,port),qint64(82));
  QTRY_VERIFY(log->toPlainText().endsWith(QString::fromLatin1(fullPacket.toHex(' ').toUpper())));
  QVERIFY(log->toPlainText().contains(QString::fromUtf8("记录=12")));
  rawHex->click();
  QTRY_VERIFY(!log->toPlainText().contains("5A A5"));
  const auto saved = runtime.protocol().dataModel()->latest();
  QVERIFY(saved);
  // Invalid/large data gets a short preview, never the entire datagram.
  const QByteArray invalid(60000, 'Z');
  QCOMPARE(sender.writeDatagram(invalid, QHostAddress::LocalHost, port), qint64(invalid.size()));
  QTRY_VERIFY(log->toPlainText().contains(QString::fromUtf8("未识别/无效包")));
  QVERIFY(!log->toPlainText().contains(QString(65, 'Z')));
  QCOMPARE(runtime.protocol().dataModel()->latest(), saved);
  panel->findChild<QPushButton *>("pbtn_UdpClear")->click();
  QTRY_VERIFY(log->toPlainText().isEmpty());
  QTest::qWait(150); QVERIFY(log->toPlainText().isEmpty());
  // Many callbacks within one display interval produce only the latest summary.
  for (int i = 0; i < 1000; ++i)
   emit runtime.protocol().frameParsed(saved);
  QVERIFY(QMetaObject::invokeMethod(&w.presenter(), "refreshDisplays"));
  QTRY_COMPARE(log->document()->blockCount(), 1);
  QTRY_VERIFY(log->toPlainText().contains("mp.wavelength"));
  // Exercise the document's actual limit after more than 200 display intervals.
  for (int i = 0; i < 220; ++i) {
   emit runtime.protocol().frameParsed(saved);
   QVERIFY(QMetaObject::invokeMethod(&w.presenter(), "refreshDisplays"));
  }
  QTRY_COMPARE(log->document()->blockCount(), 200);
  QCOMPARE(log->toPlainText().split('\n').size(),400);
  for(auto block=log->document()->begin();block.isValid();block=block.next())
   QCOMPARE(block.text().split(QChar(0x2028)).size(),2);
  QVERIFY(log->toPlainText().size() < 100000);
  emit transport.rawDataReceived(communication::Channel::Serial, "serial text", {});
  QTRY_VERIFY(serial->toPlainText().contains("serial text"));
  QVERIFY(!w.presenter().findChild<QTimer *>("receiveLogCleanupTimer"));
  // Verify per-channel max-line trim controls (toggle off keeps all, toggle on trims oldest).
  auto *autoTrim = panel->findChild<QCheckBox *>("ckbox_UdpAutoTrim");
  auto *maxLines = panel->findChild<QSpinBox *>("spin_UdpMaxLines");
  QVERIFY(autoTrim && maxLines);
  QVERIFY(autoTrim->isChecked());
  QCOMPARE(maxLines->value(), 200);
  maxLines->setValue(50);
  QTRY_COMPARE(log->maximumBlockCount(), 50);
  QTRY_COMPARE(log->document()->blockCount(), 50);
  autoTrim->click();
  QTRY_COMPARE(log->maximumBlockCount(), 0);
  QVERIFY(!maxLines->isEnabled());
  for (int i = 0; i < 60; ++i) {
   emit runtime.protocol().frameParsed(saved);
   QVERIFY(QMetaObject::invokeMethod(&w.presenter(), "refreshDisplays"));
  }
  QTRY_COMPARE(log->document()->blockCount(), 110);
  autoTrim->click();
  QTRY_VERIFY(maxLines->isEnabled());
  QTRY_COMPARE(log->maximumBlockCount(), 50);
  QTRY_COMPARE(log->document()->blockCount(), 50);
  QCOMPARE(runtime.protocol().dataModel()->latest(), saved);
  // Logs resume normally; the serial and parser state remain independent.
  QCOMPARE(sender.writeDatagram(packet, QHostAddress::LocalHost, port), qint64(packet.size()));
  QTRY_VERIFY(log->toPlainText().contains("mp.wavelength"));
  QVERIFY(serial->toPlainText().contains("serial text"));
  qunsetenv("FOSD_CONFIG_FILE");
 }
 void acquisitionToDisplayAndFiles() {
  using namespace fosd; using namespace fosd::ui::classic;
  QTemporaryDir dir; qputenv("FOSD_CONFIG_FILE",dir.filePath("配置.ini").toUtf8());
  TestWindow w; w.show(); QVERIFY(QTest::qWaitForWindowExposed(&w)); QTest::qWait(100);
  QVERIFY(w.model().setReconstructionMethod(Calculation::ReconstructionMethod::HyyIfe));
  auto *connection=w.panelView(PanelId::Connection); auto *cw=w.panelWidget(PanelId::Connection);
  QUdpSocket reserve; QVERIFY(reserve.bind(QHostAddress(QHostAddress::LocalHost),quint16(0))); quint16 port=reserve.localPort(); reserve.close();
  connection->applyFields({{"cbox_CommuteChoose",QVariantMap{{"index",0}}},{"cbox_LocakIP",QVariantMap{{"text","127.0.0.1"}}},{"edit_LocalPort",QString::number(port)},{"edit_TargetIP","127.0.0.1"},{"edit_TargetPort","9000"}});
  QSignalSpy frames(&w.model().protocol(),&protocol::ProtocolControl::frameParsed);
  QSignalSpy configured(&w.model().calculation(),&Calculation::CalculationControl::configurationAccepted);
  cw->findChild<QPushButton *>("pbtn_OpenNet")->click(); QTest::qWait(150);
  QUdpSocket sender;
  auto send=[&](float delta){ QCOMPARE(sender.writeDatagram(jcs(delta),QHostAddress::LocalHost,port),qint64(jcs(delta).size())); };
  send(0); QTRY_COMPARE(frames.count(),1);
  cw->findChild<QPushButton *>("pbtn_WaveLengthReset")->click(); QTest::qWait(50);
  for(int i=0;i<20;++i) {send(0); QTRY_COMPARE(frames.count(),i+2);}
  QTRY_COMPARE(configured.count(),1);
  const auto model=dir.filePath("中文模型.stl"); QFile file(model); QVERIFY(file.open(QIODevice::WriteOnly));
  file.write("solid t\nfacet normal 0 0 1\nouter loop\nvertex 100 0 0\nvertex 700 10 0\nvertex 1300 0 0\nendloop\nendfacet\nendsolid t\n"); file.close();
  w.selectedFile=model; QSignalSpy models(&w.model().calculation(),&Calculation::CalculationControl::modelAccepted);
  w.panelWidget(PanelId::ModelPanel)->findChild<QPushButton *>("pbtn_ModelLoad")->click(); QTRY_COMPARE(models.count(),1);
  auto *solveStart=cw->findChild<QPushButton *>("pbtn_CalculationStart");
  auto *solveStop=cw->findChild<QPushButton *>("pbtn_CalculationStop");
  auto *displayStart=w.findChild<QAction *>("actionStart");
  auto *displayPause=w.findChild<QAction *>("actionPause");
  auto *displayStop=w.findChild<QAction *>("actionStop");
  QVERIFY(solveStart && solveStop && displayStart && displayPause && displayStop);
  QVERIFY(solveStart->isEnabled() && !solveStop->isEnabled());
  QVERIFY(!displayStart->isEnabled() && !displayPause->isEnabled() && !displayStop->isEnabled());
  QVERIFY(!w.model().setDisplayState(application::DisplayState::Running));
  solveStart->click();
  QVERIFY(!solveStart->isEnabled() && solveStop->isEnabled());
  auto *solveState=cw->findChild<QLabel *>("label_SolveRuntimeState");
  auto *solveInputs=cw->findChild<QLabel *>("label_SolveInputCount");
  auto *solveMetric=cw->findChild<QLabel *>("label_SolveMetricValue");
  QVERIFY(solveState && solveInputs && solveMetric);
  QCOMPARE(solveState->text(), QString::fromUtf8("等待首个结果"));
  QCOMPARE(solveMetric->text(), QStringLiteral("--"));
  QVERIFY(displayStart->isEnabled());
  QCOMPARE(w.model().state().display, application::DisplayState::Stopped);
  displayStart->trigger();
  QTRY_VERIFY(!displayStart->isEnabled() && displayPause->isEnabled() && displayStop->isEnabled());
  w.selectPage(1); send(.02f);
  QTRY_VERIFY(w.model().calculation().dataModel()->latest());
  QCOMPARE(w.model().calculation().dataModel()->latest()->algorithmId,QString("HYY.IFE"));
  QTRY_COMPARE(solveState->text(), QString::fromUtf8("解算运行中"));
  QCOMPARE(solveInputs->text(), QString::fromUtf8("12 点"));
  QVERIFY(solveMetric->text().endsWith(" mm"));
  QTest::qWait(150); auto selected=w.model().visualization().selectPoint(0); QVERIFY(selected.valid);
  displayPause->trigger();
  QVERIFY(displayStart->isEnabled() && !displayPause->isEnabled() && displayStop->isEnabled());
  QTest::qWait(50);
  auto frozen=w.model().visualization().selectedPoint().displayPositionMm;
  auto revision=w.model().calculation().dataModel()->latest()->revision;
  send(.04f); QTRY_VERIFY(w.model().calculation().dataModel()->latest()->revision>revision);
  QTest::qWait(100); QVERIFY(w.model().visualization().selectedPoint().displayPositionMm==frozen);
  w.selectedFile=dir.filePath("波长曲线.png"); cw->findChild<QPushButton *>("pbtn_SaveSpectrum")->click();
  QTRY_VERIFY(QFileInfo(w.selectedFile).size()>0); QVERIFY(!QImage(w.selectedFile).isNull());
  QSignalSpy started(&w.model().calculation().storage(),&storage::StorageControl::started);
  w.selectedFile=dir.filePath("波长.csv");
  cw->findChild<QCheckBox *>("ckbox_SaveAutoName")->click();
  cw->findChild<QPushButton *>("pbtn_SaveDynamic")->click();
  QTRY_COMPARE(started.count(),1); send(.06f); QTest::qWait(100);
  w.selectPage(0);
  for (const auto name : {"frame_SolveRuntime", "frame_RecordingRuntime"}) {
   auto *card=cw->findChild<QWidget *>(name);
   QVERIFY(card);
   QTRY_VERIFY(card->height() >= card->minimumSizeHint().height());
  }
  const QString previewPath = qEnvironmentVariable("FOSD_RUNTIME_STATUS_SCREENSHOT");
  if (!previewPath.isEmpty()) {
   auto *recordingState=cw->findChild<QLabel *>("label_RecordingRuntimeState");
   QVERIFY(recordingState);
   QTRY_COMPARE(recordingState->text(), QString::fromUtf8("正在记录"));
   auto *solveGroup=cw->findChild<QWidget *>("groupBox_run");
   auto *saveGroup=cw->findChild<QWidget *>("groupBox_save");
   QVERIFY(solveGroup && saveGroup);
   const QRect crop=solveGroup->geometry().united(saveGroup->geometry()).adjusted(-8,-4,8,4);
   QVERIFY(cw->grab(crop).save(previewPath));
  }
  cw->findChild<QPushButton *>("pbtn_SaveDynamic")->click();
  QTRY_VERIFY(!cw->findChild<QPushButton *>("pbtn_SaveDynamic")->isChecked());
  QTRY_VERIFY(QFileInfo(w.selectedFile).size()>0);
  displayStop->trigger();
  QVERIFY(w.model().state().solving && displayStart->isEnabled());
  displayStart->trigger();
  solveStop->click();
  QCOMPARE(w.model().state().display, application::DisplayState::Stopped);
  QVERIFY(!w.model().state().solving && !w.model().result());
  QCOMPARE(solveState->text(), QString::fromUtf8("未启动"));
  QCOMPARE(solveMetric->text(), QStringLiteral("--"));
  QVERIFY(solveStart->isEnabled() && !solveStop->isEnabled());
  QVERIFY(!displayStart->isEnabled() && !displayPause->isEnabled() && !displayStop->isEnabled());
  QVERIFY(!w.model().setDisplayState(application::DisplayState::Running));
  solveStart->click();
  QVERIFY(displayStart->isEnabled());
  displayStart->trigger();
  displayPause->trigger();
  solveStop->click();
  QCOMPARE(w.model().state().display, application::DisplayState::Stopped);
  QVERIFY(!displayStart->isEnabled() && !displayPause->isEnabled() && !displayStop->isEnabled());
  QCOMPARE(w.model().connectionState(communication::Channel::Udp),communication::ConnectionState::Ready);
  cw->findChild<QPushButton *>("pbtn_OpenNet")->click();
  qunsetenv("FOSD_CONFIG_FILE");
 }
 void classicComposition() {
 using namespace fosd::ui::classic;
 ParameterTestIsolation isolated; isolated.reset();
 ClassicWorkbench w; w.show(); QVERIFY(QTest::qWaitForWindowExposed(&w));
 QVERIFY(w.renderHost()->surface()->findChild<QVTKOpenGLNativeWidget *>());
 for (int panel = int(PanelId::Main); panel <= int(PanelId::HardwareData); ++panel)
  QVERIFY(w.panelView(PanelId(panel)));
 w.selectPage(1);
 QTRY_VERIFY(w.panelWidget(PanelId::Visualization)->findChild<QStatusBar *>("statusBar_SelectedPoint")->isVisible());
 }
 void autoLoadAndSwitchAlgorithmModels() {
  using namespace fosd;
  using Calculation::ReconstructionMethod;
  using ui::classic::PanelId;
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  QVERIFY(QDir(dir.path()).mkpath("data/Model"));

  const QString wingStl = dir.filePath("data/Model/LeftWing2_new.stl");
  const QString imuStl = dir.filePath("data/Model/imu_flat_reference_800x400mm.stl");
  const QString overrideStl = dir.filePath("override_wing.stl");

  auto writeStl = [](const QString &filePath, int triangles) {
   QFile f(filePath);
   if (!f.open(QIODevice::WriteOnly))
    return false;
   f.write("solid m\n");
   for (int i = 0; i < triangles; ++i) {
    const QByteArray tri = QString(
        "facet normal 0 0 1\nouter loop\n"
        "vertex %1 100 0\nvertex %2 100 0\nvertex %1 200 0\n"
        "endloop\nendfacet\n")
        .arg(100 + i * 50)
        .arg(130 + i * 50)
        .toUtf8();
    f.write(tri);
   }
   f.write("endsolid m\n");
   f.close();
   return true;
  };
  QVERIFY(writeStl(wingStl, 1));      // 3 unique vertices
  QVERIFY(writeStl(imuStl, 2));       // 6 unique vertices
  QVERIFY(writeStl(overrideStl, 3));  // 9 unique vertices

  struct RestoreEnv {
   QByteArray oldConfig;
   bool hadConfig;
   ~RestoreEnv() {
    if (hadConfig)
     qputenv("FOSD_CONFIG_FILE", oldConfig);
    else
     qunsetenv("FOSD_CONFIG_FILE");
   }
  } restore{qgetenv("FOSD_CONFIG_FILE"), qEnvironmentVariableIsSet("FOSD_CONFIG_FILE")};
  qputenv("FOSD_CONFIG_FILE", dir.filePath("parameters.ini").toUtf8());

  TestWindow w;
  w.show();
  w.selectPage(1);
  QVERIFY(QTest::qWaitForWindowExposed(&w));

  auto &model = w.model();
  auto *page = w.panelWidget(PanelId::Visualization);
  auto *methods = page->findChild<QComboBox *>("cbox_ReconstructionMethod");
  auto *hint = page->findChild<QWidget *>("widget_ModelPlaceholder");
  auto *modelPanel = w.panelWidget(PanelId::ModelPanel);
  auto *replaceBtn = modelPanel->findChild<QPushButton *>("pbtn_ModelLoad");
  QVERIFY(methods && hint && replaceBtn);
  QCOMPARE(replaceBtn->text(), QString::fromUtf8("替换模型"));

  // 1. Startup stays in preview even with a model available for HyyIfe.
  QCOMPARE(methods->currentIndex(), 0);
  QCOMPARE(model.state().reconstructionMethod, ReconstructionMethod::ModelPreview);
  QVERIFY(!model.state().hasModel && !model.state().solving);
  QVERIFY(!model.state().modelPending);
  QTRY_VERIFY(hint->isVisible());
  QSignalSpy loadedSpy(&model.visualization(), &visualization::VisualizationControl::modelLoaded);
  QTest::keyClick(methods, Qt::Key_Down);
  QCOMPARE(model.state().reconstructionMethod, ReconstructionMethod::HyyIfe);
  QTRY_VERIFY(model.state().hasModel && !model.state().modelPending);
  QCOMPARE(loadedSpy.count(), 1);
  QCOMPARE(QFileInfo(model.loadedModelPath()).canonicalFilePath(),
           QFileInfo(wingStl).canonicalFilePath());
  QVERIFY(model.isModelAutoLoaded());
  QCOMPARE(model.originalModel()->size(), 3);
  QTRY_VERIFY(!hint->isVisible());

  loadedSpy.clear();
  auto select = [methods](int index) {
   methods->setCurrentIndex(index);
   return QMetaObject::invokeMethod(methods, "activated", Q_ARG(int, index));
  };

  // 2. Switching HyyIfe -> Wing3FbgIfe reuses LeftWing2_new.stl without reloading.
  QVERIFY(select(2));
  QCOMPARE(model.state().reconstructionMethod, ReconstructionMethod::Wing3FbgIfe);
  QCOMPARE(loadedSpy.count(), 0);
  QCOMPARE(model.originalModel()->size(), 3);

  // 3. Switching Wing3FbgIfe -> ImuBSpline auto-loads imu_flat_reference_800x400mm.stl.
  QVERIFY(select(4));
  QCOMPARE(model.state().reconstructionMethod, ReconstructionMethod::ImuBSpline);
  QCOMPARE(loadedSpy.count(), 1);
  QTRY_VERIFY(!model.state().modelPending);
  QCOMPARE(QFileInfo(model.loadedModelPath()).canonicalFilePath(),
           QFileInfo(imuStl).canonicalFilePath());
  QCOMPARE(model.originalModel()->size(), 6);

  // 4. Switching ImuBSpline -> ImuBSplineSurface reuses imu_flat_reference_800x400mm.stl.
  QVERIFY(select(5));
  QCOMPARE(model.state().reconstructionMethod, ReconstructionMethod::ImuBSplineSurface);
  QCOMPARE(loadedSpy.count(), 1);
  QCOMPARE(model.originalModel()->size(), 6);

  // 5. Optional manual override via "替换模型" replaces current model, and switching back
  //    to HyyIfe automatically loads LeftWing2_new.stl again.
  w.selectedFile = overrideStl;
  replaceBtn->click();
  QCOMPARE(loadedSpy.count(), 2);
  QTRY_VERIFY(!model.state().modelPending);
  QVERIFY(!model.isModelAutoLoaded());
  QCOMPARE(model.originalModel()->size(), 9);

  QVERIFY(select(1));
  QCOMPARE(model.state().reconstructionMethod, ReconstructionMethod::HyyIfe);
  QCOMPARE(loadedSpy.count(), 3);
  QTRY_VERIFY(!model.state().modelPending);
  QVERIFY(model.isModelAutoLoaded());
  QCOMPARE(model.originalModel()->size(), 3);

  // 6. If the target algorithm's mapped model file is missing, unload the mismatched auto model.
  QVERIFY(QFile::remove(imuStl));
  QSignalSpy noticeSpy(&model, &application::WorkbenchModel::messageChanged);
  QVERIFY(select(4));
  QVERIFY(!model.state().hasModel);
  QTRY_VERIFY(hint->isVisible());
  QVERIFY(noticeSpy.count() > 0);

  // The empty preset starts blank and keeps imported meshes out of reconstruction.
  QVERIFY(select(1));
  QTRY_VERIFY(model.state().hasModel && !model.state().modelPending);
  auto *start = page->findChild<QAction *>("actionStart");
  QVERIFY(start && !start->isEnabled());
  Calculation::CalculationConfiguration calibration;
  calibration.strainCalibration.A = 1.0;
  calibration.strainCalibration.originalWavelength.assign(12, 1550.0);
  for (int channel = 0; channel < 12; ++channel) {
   calibration.channelCalibration.channelIndices.push_back(channel);
   calibration.channelCalibration.calibrationFactors.push_back(1.0);
  }
  QVERIFY(model.applyCalibration(calibration));
  QTRY_VERIFY(model.state().fbgConfigured && !model.state().configurationPending);
  QVERIFY(model.setCalculationRunning(true));
  QVERIFY(start->isEnabled());
  start->trigger();
  QCOMPARE(model.state().display, application::DisplayState::Running);
  loadedSpy.clear();
  QVERIFY(select(0));
  QCOMPARE(model.state().reconstructionMethod, ReconstructionMethod::ModelPreview);
  QCOMPARE(model.state().display, application::DisplayState::Stopped);
  QVERIFY(!model.state().hasModel && !model.state().solving);
  QCOMPARE(loadedSpy.count(), 0);
  QTRY_VERIFY(hint->isVisible());

  replaceBtn->click();
  QCOMPARE(loadedSpy.count(), 1);
  QVERIFY(model.state().hasModel && !model.state().modelPending);
  QVERIFY(!model.isModelAutoLoaded());
  QCOMPARE(model.originalModel()->size(), 9);
  QTRY_VERIFY(!hint->isVisible());
  QVERIFY(!start->isEnabled());
  QVERIFY(!model.setDisplayState(application::DisplayState::Running));
  QVERIFY(!model.setCalculationRunning(true));
  QVERIFY(!model.displayedResult());

  QVERIFY(select(1));
  QTRY_VERIFY(model.state().hasModel && !model.state().modelPending);
  QVERIFY(model.isModelAutoLoaded());
  QCOMPARE(model.originalModel()->size(), 3);
  QVERIFY(start->isEnabled());
 }
 void spectrumDynamicRefreshLegendAndTableScroll() {
  using namespace fosd; using namespace fosd::ui::classic; using namespace communication;
  QTemporaryDir dir; qputenv("FOSD_CONFIG_FILE", dir.filePath("spectrum-fixes.ini").toUtf8());
  TestWindow w;
  w.resize(1280, 760);
  w.show();
  auto *panel = w.panelWidget(PanelId::Connection);
  auto *sourceSwitch = panel->findChild<SwitchControl *>("switch_DataSource");
  auto *tabs = panel->findChild<QTabWidget *>("tabWidget");
  auto *plot = panel->findChild<QCustomPlot *>("cplot_Spectrum");
  auto *table = panel->findChild<QTableView *>("tablev_Wavelength");
  QVERIFY(sourceSwitch && tabs && plot && table);

  // Switch to Serial mode and open the spectrum tab.
  tabs->setCurrentWidget(panel->findChild<QWidget *>("tab_guangpu"));
  sourceSwitch->setToggle(true);
  emit sourceSwitch->toggled(true);
  QTRY_COMPARE(w.model().wavelengthSource(), protocol::WavelengthSource::Serial);

  // 1. Dynamic refresh: absent sensors are pruned immediately instead of leaving stale curves.
  const QByteArray threeSensors = "CH0_S0=1541.0\nCH0_S1=1544.0\nCH0_S2=1547.0";
  w.model().protocol().parseFrame(Channel::Serial, threeSensors, {});
  QTRY_COMPARE(plot->graphCount(), 3);
  const QByteArray twoSensors = "CH0_S0=1541.5\nCH0_S2=1547.5";
  w.model().protocol().parseFrame(Channel::Serial, twoSensors, {});
  QTRY_COMPARE(plot->graphCount(), 2);
  QStringList names;
  for (int i = 0; i < plot->graphCount(); ++i)
   names.append(plot->graph(i)->name());
  QVERIFY(!names.contains(QStringLiteral("CH1_2")));
  QVERIFY(names.contains(QStringLiteral("CH1_1")));
  QVERIFY(names.contains(QStringLiteral("CH1_3")));

  // 2. Legend layout: 24 sensors are arranged in a multi-column grid below the plot.
  QByteArray many1, many2;
  for (int i = 0; i < 24; ++i) {
   many1 += QString("CH0_S%1=%2\n").arg(i).arg(1530.0 + i * 1.0, 0, 'f', 3).toLatin1();
   many2 += QString("CH0_S%1=%2\n").arg(i).arg(1530.5 + i * 1.0, 0, 'f', 3).toLatin1();
  }
  w.model().protocol().parseFrame(Channel::Serial, many1.trimmed(), {});
  QTRY_COMPARE(plot->graphCount(), 24);
  QCOMPARE(plot->plotLayout()->element(1, 0), static_cast<QCPLayoutElement *>(plot->legend));
  QCOMPARE(plot->legend->fillOrder(), QCPLayoutGrid::foColumnsFirst);
  QVERIFY(plot->legend->columnCount() > 1);
  QVERIFY(plot->legend->rowCount() < 24);

  // 3. Table scroll preservation: refreshing rows in place keeps the vertical scrollbar position.
  QTRY_COMPARE(table->model()->rowCount(), 24);
  tabs->setCurrentWidget(panel->findChild<QWidget *>("tab_bochang"));
  table->setMaximumHeight(160);
  QTest::qWait(50);
  QScrollBar *vbar = table->verticalScrollBar();
  QVERIFY(vbar && vbar->maximum() > 0);
  const int targetScroll = qMax(1, vbar->maximum() / 2);
  vbar->setValue(targetScroll);
  const int scrollBefore = vbar->value();
  QVERIFY(scrollBefore > 0);
  w.model().protocol().parseFrame(Channel::Serial, many2.trimmed(), {});
  QTRY_COMPARE(table->model()->index(0, 2).data().toString(), QStringLiteral("1530.500000"));
  QCOMPARE(vbar->value(), scrollBefore);
  qunsetenv("FOSD_CONFIG_FILE");
 }};
int main(int argc,char **argv) { QSurfaceFormat::setDefaultFormat(QVTKOpenGLNativeWidget::defaultFormat()); QApplication a(argc,argv); WorkbenchMainTests t; return QTest::qExec(&t,argc,argv); }
#include "workbench_main_tests.moc"
