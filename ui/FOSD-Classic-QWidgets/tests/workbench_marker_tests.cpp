#include "FOSD-Classic-QWidgets/model/WorkbenchModel.h"
#include "FOSD-Classic-QWidgets/application/IWorkbenchView.h"
#include "FOSD-Classic-QWidgets/features/visualization/presenters/ModelPanelPresenter.h"
#include "FOSD-Classic-QWidgets/features/visualization/presenters/VisualizationPresenter.h"
#include "FOSD-Classic-QWidgets/features/visualization/views/docks/disp3dviewdockpanel.h"
#include "FOSD-Classic-QWidgets/features/visualization/views/keypoints/disp3dkeypointedit.h"
#include "FOSD-Classic-QWidgets/features/visualization/views/keypoints/disp3dkeypointselect.h"
#include "../../../test/ParameterTestIsolation.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QLineEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QSignalSpy>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QtTest>
#include <cmath>
#include <vtkAutoInit.h>
VTK_MODULE_INIT(vtkRenderingOpenGL2);
VTK_MODULE_INIT(vtkRenderingFreeType);
VTK_MODULE_INIT(vtkInteractionStyle);

using namespace fosd;
using namespace fosd::ui::classic;

class WorkbenchMarkerTests final : public QObject {
    Q_OBJECT
    ParameterTestIsolation m_parameters;

private slots:
    void init() {
        m_parameters.reset();
    }

    void editAndDisplayThroughPresenters() {
        QTemporaryDir directory;
        QFile file(directory.filePath("model.stl"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("solid t\nfacet normal 0 0 1\nouter loop\nvertex 100 0 0\nvertex 700 50 "
                   "0\nvertex 1300 0 0\nendloop\nendfacet\nendsolid t\n");
        file.close();
        application::WorkbenchModel runtime;
        KeyPointEditView edit;
        KeyPointSelectView display;
        ModelPanelPresenter editPresenter(PanelId::KeyPointEdit, &edit);
        ModelPanelPresenter displayPresenter(PanelId::KeyPointSelect, &display);
        editPresenter.setModel(&runtime);
        displayPresenter.setModel(&runtime);
        auto *combo = display.findChild<QComboBox *>("cbox_KeyPointID");
        auto *source = display.findChild<QComboBox *>("cbox_PointSource");
        auto *table = display.findChild<QTableWidget *>("tablew_PointPara");
        QVERIFY(combo && source && table);
        QVERIFY(runtime.visualization().loadModel(file.fileName()));
        QTRY_COMPARE(combo->count(), 3);
        QCOMPARE(runtime.visualization().keyPoints().size(), 3);
        QVERIFY(runtime.visualization().displayedPoints().isEmpty());

        combo->setCurrentText("1");
        display.findChild<QPushButton *>("pbtn_AddPoint")->click();
        QTRY_COMPARE(runtime.visualization().displayedPoints().size(), 1);
        QCOMPARE(runtime.visualization().keyPoints().size(), 3);
        QVERIFY(runtime.visualization().selectPoint(1).valid);
        edit.findChild<QLineEdit *>("edit_IDKeyPoint")->setText("1");
        edit.findChild<QPushButton *>("pbtn_RemoveKeyPoint")->click();
        QTRY_COMPARE(runtime.visualization().keyPoints().size(), 2);
        QVERIFY(!runtime.visualization().selectedPoint().valid);
        QVERIFY(runtime.visualization().displayedPoints().isEmpty());
        QTRY_COMPARE(combo->count(), 2);

        combo->setCurrentText("2");
        display.findChild<QPushButton *>("pbtn_AddPoint")->click();
        QTRY_COMPARE(table->rowCount(), 1);
        source->setCurrentIndex(1);
        displayPresenter.execute("cbox_PointSource");
        QTRY_VERIFY(display.findChild<QLineEdit *>("edit_ExternalX")->isEnabled());
        display.findChild<QLineEdit *>("edit_ExternalPointID")->setText("99");
        display.findChild<QLineEdit *>("edit_ExternalX")->setText("2000");
        display.findChild<QLineEdit *>("edit_ExternalY")->setText("3000");
        display.findChild<QLineEdit *>("edit_ExternalZ")->setText("4000");
        display.findChild<QPushButton *>("pbtn_AddPoint")->click();
        QTRY_COMPARE(table->rowCount(), 2);
        QCOMPARE(runtime.visualization().keyPoints().size(), 2);
        QCOMPARE(runtime.visualization().displayedPointInfos()[1].displayPositionMm[0], 2000.0);

        // A non-key model vertex cannot be disguised as an external point.
        QSignalSpy responses(&displayPresenter, &PanelPresenter::actionFinished);
        display.findChild<QLineEdit *>("edit_ExternalPointID")->setText("1");
        display.findChild<QPushButton *>("pbtn_AddPoint")->click();
        QTRY_COMPARE(responses.count(), 1);
        QVERIFY(!responses.last()[1].toBool());
        QCOMPARE(table->rowCount(), 2);

        // Deformation refresh preserves selected row IDs, enabling safe deletion during updates.
        table->selectRow(0);
        runtime.visualization().setExpectedModelRevision(7);
        core::CalculationResult result;
        result.revision = 1;
        result.modelRevision = 7;
        result.meshGeometry = runtime.originalGeometry();
        result.flatDisplacementsMm = {1, 2, 3, 2, 3, 4, 3, 4, 5};
        runtime.visualization().applyResult(
            std::make_shared<const core::CalculationResult>(result));
        display.findChild<QRadioButton *>("radioButton")->click();
        QTRY_COMPARE(table->item(0, 1)->text(), QString("3.00"));
        QTRY_VERIFY(display.values()
                        .value("tablew_PointPara.selectedIds")
                        .toList()
                        .contains(QVariant(qlonglong(2))));
        display.findChild<QPushButton *>("pbtn_DeletePoint")->click();
        QTRY_COMPARE(runtime.visualization().displayedPoints().size(), 1);
        QCOMPARE(runtime.visualization().displayedPoints()[0].pointId, vtkIdType(99));
        QCOMPARE(runtime.visualization().keyPoints().size(), 2);

        edit.findChild<QPushButton *>("pbtn_ClearAll")->click();
        QTRY_VERIFY(runtime.visualization().keyPoints().isEmpty());
        QCOMPARE(runtime.visualization().displayedPoints().size(), 1);
        // Region editing uses original coordinates, even after the mesh has deformed.
        const char *names[] = {"edit_Box1X", "edit_Box1Y", "edit_Box1Z",
                               "edit_Box2X", "edit_Box2Y", "edit_Box2Z"};
        const char *values[] = {"99", "-1", "-1", "101", "1", "1"};
        for (int i = 0; i < 6; ++i)
            edit.findChild<QLineEdit *>(names[i])->setText(values[i]);
        edit.findChild<QPushButton *>("pbtn_AddBox")->click();
        QTRY_COMPARE(runtime.visualization().keyPoints().size(), 1);
        QCOMPARE(runtime.visualization().keyPoints()[0].pointId, vtkIdType(0));
        edit.findChild<QPushButton *>("pbtn_RemoveBox")->click();
        QTRY_VERIFY(runtime.visualization().keyPoints().isEmpty());
        edit.findChild<QPushButton *>("pbtn_SelectAll")->click();
        QTRY_COMPARE(runtime.visualization().keyPoints().size(), 3);
        display.findChild<QPushButton *>("pbtn_DisplayAllKeys")->click();
        QTRY_COMPARE(runtime.visualization().displayedPoints().size(), 4);
        display.findChild<QPushButton *>("pbtn_ClearDisplayed")->click();
        QTRY_VERIFY(runtime.visualization().displayedPoints().isEmpty());
        QCOMPARE(runtime.visualization().keyPoints().size(), 3);
    }

    void cubeControlsAndLiveImuPose() {
        using communication::ConnectionState;
        using Calculation::ReconstructionMethod;
        using visualization::KeyPointOrientation;
        using visualization::KeyPointShape;
        application::WorkbenchModel runtime;
        ScenePanelView scene;
        KeyPointSelectView display;
        VisualizationPresenter scenePresenter(PanelId::ScenePanel, &scene);
        ModelPanelPresenter displayPresenter(PanelId::KeyPointSelect, &display);
        scenePresenter.setModel(&runtime);
        displayPresenter.setModel(&runtime);
        scenePresenter.initialize();
        auto *shape = scene.findChild<QComboBox *>("cbox_KeyPointShape");
        auto *xAxis = scene.findChild<QCheckBox *>("ckbox_MarkerAxisX");
        auto *yaw = scene.findChild<QDoubleSpinBox *>("spin_MarkerYaw");
        auto *imu = display.findChild<QComboBox *>("cbox_PointImu");
        auto *size = display.findChild<QDoubleSpinBox *>("spin_PointCubeSide");
        auto *table = display.findChild<QTableWidget *>("tablew_PointPara");
        auto *add = display.findChild<QPushButton *>("pbtn_AddPoint");
        auto *bind = display.findChild<QPushButton *>("pbtn_BindSelectedPointImu");
        auto *key = display.findChild<QComboBox *>("cbox_KeyPointID");
        auto *label = display.findChild<QLineEdit *>("edit_DisplayLabel");
        QVERIFY(shape && xAxis && yaw && imu && size && table && add && bind && key && label);
        QCOMPARE(shape->currentIndex(), 0);
        QVERIFY(!xAxis->isEnabled() && !imu->isEnabled());
        QCOMPARE(imu->count(), core::ImuCount + 1);

        QTemporaryDir directory;
        QFile file(directory.filePath("model.stl"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("solid t\nfacet normal 0 0 1\nouter loop\nvertex 250 310 0\n"
                   "vertex 450 310 0\nvertex 250 410 0\nendloop\nendfacet\nendsolid t\n");
        file.close();
        QVERIFY(runtime.setReconstructionMethod(ReconstructionMethod::ImuBSpline));
        QVERIFY(runtime.loadModel(file.fileName()));
        QTRY_VERIFY(!runtime.state().configurationPending && !runtime.state().modelPending);
        QCOMPARE(runtime.keyPointShape(), KeyPointShape::Cube);
        QCOMPARE(shape->currentIndex(), 1);
        QVERIFY(xAxis->isEnabled() && imu->isEnabled());
        xAxis->click();
        yaw->setValue(-75.0);
        QVERIFY(QMetaObject::invokeMethod(yaw, "editingFinished"));
        QCOMPARE(runtime.keyPointAxesSettings().visible[0], false);
        QCOMPARE(runtime.keyPointAxesSettings().initialEulerDegrees[2], -75.0);

        auto &protocol = runtime.protocol();
        emit protocol.imuStateChanged(ConnectionState::Connected);
        core::ImuQuaternionSample sample;
        sample.address = core::ImuFirstAddress + 1;
        const auto firstPose = KeyPointOrientation::fromEulerDegrees({{0, 0, 30}});
        sample.quaternionWxyz = firstPose.quaternionWxyz;
        emit protocol.imuSampleReady(sample);
        QVERIFY(!runtime.state().imuFrameAvailable);
        imu->setCurrentIndex(imu->findData(int(sample.address)));
        size->setValue(12.5);
        key->setCurrentText("0");
        label->setText("sensor");
        add->click();
        QCOMPARE(runtime.displayedPoints().size(), 1);
        QCOMPARE(runtime.displayedPoints()[0].imuAddress, sample.address);
        QCOMPARE(runtime.displayedPoints()[0].cubeSideLengthMm, 12.5);
        QVERIFY(runtime.displayedPoints()[0].orientation.quaternionWxyz == firstPose.quaternionWxyz);
        QCOMPARE(table->item(0, 5)->text(), QString("0x51"));
        QCOMPARE(table->item(0, 6)->text(), QString("0.0 / 0.0 / 30.0"));
        QVERIFY(!bind->isEnabled());
        table->selectRow(0);
        QVERIFY(bind->isEnabled());

        const auto livePose = KeyPointOrientation::fromEulerDegrees({{0, 0, 60}});
        sample.quaternionWxyz = livePose.quaternionWxyz;
        emit protocol.imuSampleReady(sample);
        sample.address = core::ImuFirstAddress;
        sample.quaternionWxyz = firstPose.quaternionWxyz;
        emit protocol.imuSampleReady(sample);
        QTRY_COMPARE(table->item(0, 6)->text(), QString("0.0 / 0.0 / 60.0"));
        QVERIFY(table->item(0, 0)->isSelected());
        QVERIFY(!runtime.state().imuFrameAvailable);

        shape->setCurrentIndex(0);
        QVERIFY(QMetaObject::invokeMethod(shape, "activated", Q_ARG(int, 0)));
        QCOMPARE(runtime.keyPointShape(), KeyPointShape::Sphere);
        QVERIFY(!xAxis->isEnabled() && !imu->isEnabled() && !bind->isEnabled());
        yaw->setValue(45.0);
        scenePresenter.execute("spin_MarkerYaw");
        QCOMPARE(runtime.keyPointAxesSettings().initialEulerDegrees[2], -75.0);
        add->click();
        QCOMPARE(runtime.displayedPoints()[0].imuAddress, quint8(core::ImuFirstAddress + 1));
        QCOMPARE(runtime.displayedPoints()[0].cubeSideLengthMm, 12.5);
        shape->setCurrentIndex(1);
        QVERIFY(QMetaObject::invokeMethod(shape, "activated", Q_ARG(int, 1)));
        QCOMPARE(yaw->value(), -75.0);
        QCOMPARE(table->item(0, 6)->text(), QString("0.0 / 0.0 / 60.0"));

        imu->setCurrentIndex(imu->findData(int(core::ImuFirstAddress)));
        size->setValue(20.0);
        label->setText("draft");
        QVERIFY(bind->isEnabled());
        bind->click();
        QCOMPARE(runtime.displayedPoints()[0].imuAddress, core::ImuFirstAddress);
        QCOMPARE(runtime.displayedPoints()[0].cubeSideLengthMm, 12.5);
        QCOMPARE(runtime.displayedPoints()[0].label, QString("sensor"));
        QCOMPARE(table->item(0, 6)->text(), QString("0.0 / 0.0 / 30.0"));

        emit protocol.imuStateChanged(ConnectionState::Closed);
        sample.address = core::ImuFirstAddress + 1;
        emit protocol.imuSampleReady(sample);
        // Clearing the link and adding a new point while offline do not use the old sample.
        imu->setCurrentIndex(0);
        bind->click();
        QCOMPARE(runtime.displayedPoints()[0].imuAddress, quint8(0));
        QCOMPARE(table->item(0, 6)->text(), QString("0.0 / 0.0 / 0.0"));
        imu->setCurrentIndex(imu->findData(int(sample.address)));
        key->setCurrentText("1");
        add->click();
        QCOMPARE(runtime.displayedPoints().size(), 2);
        QCOMPARE(table->item(1, 6)->text(), QString("0.0 / 0.0 / 0.0"));
        emit protocol.imuStateChanged(ConnectionState::Connected);
        emit protocol.imuSampleReady(sample);
        QTRY_COMPARE(table->item(1, 6)->text(), QString("0.0 / 0.0 / 30.0"));
        QCOMPARE(table->item(0, 6)->text(), QString("0.0 / 0.0 / 0.0"));

        QVERIFY(runtime.setReconstructionMethod(ReconstructionMethod::HyyIfe));
        QCOMPARE(runtime.keyPointShape(), KeyPointShape::Sphere);
        QVERIFY(runtime.setReconstructionMethod(ReconstructionMethod::ImuBSpline));
        QCOMPARE(runtime.keyPointShape(), KeyPointShape::Cube);
    }

    void externalPointUpdatesThroughWorkbenchPipeline() {
        using Calculation::ReconstructionMethod;
        QTemporaryDir directory;
        QFile file(directory.filePath("plate.stl"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("solid t\nfacet normal 0 0 1\nouter loop\nvertex 50 110 0\n"
                   "vertex 250 110 0\nvertex 250 310 0\nendloop\nendfacet\nendsolid t\n");
        file.close();

        application::WorkbenchModel runtime;
        KeyPointSelectView display;
        ModelPanelPresenter displayPresenter(PanelId::KeyPointSelect, &display);
        displayPresenter.setModel(&runtime);
        QVERIFY(runtime.setReconstructionMethod(ReconstructionMethod::ImuBSpline));
        QVERIFY(runtime.loadModel(file.fileName()));
        QTRY_VERIFY(!runtime.state().modelPending);

        // Add external point ID 5000 at (150, 210, 0) through the UI presenter.
        auto *source = display.findChild<QComboBox *>("cbox_PointSource");
        auto *table = display.findChild<QTableWidget *>("tablew_PointPara");
        QVERIFY(source && table);
        source->setCurrentIndex(1);
        displayPresenter.execute("cbox_PointSource");
        display.findChild<QLineEdit *>("edit_ExternalPointID")->setText("5000");
        display.findChild<QLineEdit *>("edit_ExternalX")->setText("150");
        display.findChild<QLineEdit *>("edit_ExternalY")->setText("210");
        display.findChild<QLineEdit *>("edit_ExternalZ")->setText("0");
        display.findChild<QPushButton *>("pbtn_AddPoint")->click();
        QTRY_COMPARE(runtime.displayedPoints().size(), 1);

        // Set flat reference frame, then submit an inclined IMU frame
        // (uniform slope dz/dx = 0.2 => dz(150,210) = 0.2 * 100 = 20 mm).
        core::ImuFrame refFrame;
        refFrame.sequence = 0;
        for (int i = 0; i < core::ImuCount; ++i) {
            refFrame.samples[i].address = quint8(core::ImuFirstAddress + i);
            refFrame.samples[i].quaternionWxyz = {{1.0, 0.0, 0.0, 0.0}};
            refFrame.samples[i].receivedAtUtc = QDateTime::currentDateTimeUtc();
        }
        core::FrameSnapshot refSnap;
        refSnap.protocolId = QStringLiteral("wit-modbus-rtu");
        refSnap.revision = 0;
        refSnap.receivedAtUtc = QDateTime::currentDateTimeUtc();
        refSnap.data = std::make_shared<const core::ImuFrame>(refFrame);
        QSignalSpy configured(&runtime.calculation(), &Calculation::CalculationControl::configurationAccepted);
        runtime.calculation().setImuReference(std::make_shared<const core::FrameSnapshot>(refSnap));
        QTRY_VERIFY(configured.size() >= 1);

        core::ImuFrame frame;
        frame.sequence = 1;
        const double pitchRad = std::atan(-0.2);
        const std::array<double, 4> q{{std::cos(pitchRad / 2.0), 0.0, std::sin(pitchRad / 2.0), 0.0}};
        for (int i = 0; i < core::ImuCount; ++i) {
            frame.samples[i].address = quint8(core::ImuFirstAddress + i);
            frame.samples[i].quaternionWxyz = q;
            frame.samples[i].receivedAtUtc = QDateTime::currentDateTimeUtc();
        }
        core::FrameSnapshot snapshot;
        snapshot.protocolId = QStringLiteral("wit-modbus-rtu");
        snapshot.revision = 1;
        snapshot.receivedAtUtc = QDateTime::currentDateTimeUtc();
        snapshot.data = std::make_shared<const core::ImuFrame>(frame);

        QSignalSpy results(&runtime.calculation(), &Calculation::CalculationControl::resultReady);
        runtime.calculation().submitFrame(std::make_shared<const core::FrameSnapshot>(snapshot));
        QTRY_COMPARE(results.size(), 1);
        const auto result = runtime.calculation().dataModel()->latest();
        QVERIFY(result && result->externalDisplacementsMm.contains(5000));
        QVERIFY(std::abs(result->externalDisplacementsMm.value(5000)[2] - 20.0) < 1e-6);

        runtime.visualization().applyResult(result);
        const auto infos = runtime.displayedPointInfos();
        QCOMPARE(infos.size(), 1);
        QVERIFY(std::abs(infos[0].displacementMm[2] - 20.0) < 1e-6);

        display.findChild<QRadioButton *>("radioButton")->click();
        QTRY_COMPARE(table->item(0, 3)->text(), QString("20.00"));
    }

    void csvBatchImportAndPicking() {
        struct StubHost final : IWorkbenchView {
            QString fileToChoose;
            IView *panelView(PanelId) const override { return nullptr; }
            void selectPage(int) override {}
            void showPanel(PanelId) override {}
            void closePanel(PanelId) override {}
            void windowAction(PanelId, WindowAction) override {}
            void applyTheme(bool) override {}
            QString chooseFile(bool, const QString &, const QString &) override {
                return fileToChoose;
            }
        };

        QTemporaryDir directory;
        QFile stl(directory.filePath("plate.stl"));
        QVERIFY(stl.open(QIODevice::WriteOnly));
        stl.write("solid t\nfacet normal 0 0 1\nouter loop\nvertex 50 110 0\n"
                  "vertex 250 110 0\nvertex 250 310 0\nendloop\nendfacet\nendsolid t\n");
        stl.close();

        application::WorkbenchModel runtime;
        KeyPointSelectView display;
        StubHost host;
        ModelPanelPresenter displayPresenter(PanelId::KeyPointSelect, &display, &host);
        displayPresenter.setModel(&runtime);
        QVERIFY(runtime.loadModel(stl.fileName()));
        QTRY_VERIFY(!runtime.state().modelPending);

        // Clear key points first to prove CSV import restores pickable key-point membership.
        QVERIFY(runtime.setKeyPoints({}));
        QVERIFY(runtime.keyPoints().isEmpty());

        // 1. Mixed UTF-8 BOM CSV with model ID, coordinate nearest-vertex pick, and external points.
        const QString mixedCsvPath = directory.filePath("mixed.csv");
        {
            QFile csv(mixedCsvPath);
            QVERIFY(csv.open(QIODevice::WriteOnly));
            csv.write("\xEF\xBB\xBF"
                      "# Sample batch keypoint import\n"
                      "ID,来源,名称,X(mm),Y(mm),Z(mm),IMU,方块边长,拾取半径\n"
                      "0,model,origin-node,,,,0x50,10,\n"
                      ",pick,picked-corner,248.5,111.5,0.2,0x51,12,5\n"
                      "5000,external,IMU-0,150,210,0,0x52,14,\n"
                      ",external,auto-ext,350,210,0,,16,\n");
        }
        host.fileToChoose = mixedCsvPath;
        auto *importBtn = display.findChild<QPushButton *>("pbtn_ImportCsv");
        auto *table = display.findChild<QTableWidget *>("tablew_PointPara");
        QVERIFY(importBtn && table);
        QSignalSpy finished(&displayPresenter, &PanelPresenter::actionFinished);
        importBtn->click();
        QTRY_COMPARE(finished.count(), 1);
        QVERIFY2(finished.last()[1].toBool(), qPrintable(finished.last()[2].toString()));
        QCOMPARE(runtime.displayedPoints().size(), 4);
        QCOMPARE(table->rowCount(), 4);
        // Model point 0 and picked nearest vertex 1 are now in keyPoints and pickable!
        QVERIFY(runtime.visualization().selectPoint(0).valid);
        QVERIFY(runtime.visualization().selectPoint(1).valid);
        const auto pts = runtime.displayedPoints();
        QCOMPARE(pts[0].pointId, vtkIdType(0));
        QCOMPARE(pts[0].source, visualization::DisplayedPointSource::Model);
        QCOMPARE(pts[0].label, QString("origin-node"));
        QCOMPARE(pts[0].imuAddress, quint8(0x50));
        QCOMPARE(pts[1].pointId, vtkIdType(1));
        QCOMPARE(pts[1].source, visualization::DisplayedPointSource::Model);
        QCOMPARE(pts[1].label, QString("picked-corner"));
        QCOMPARE(pts[1].imuAddress, quint8(0x51));
        QCOMPARE(pts[2].pointId, vtkIdType(5000));
        QCOMPARE(pts[2].source, visualization::DisplayedPointSource::External);
        QCOMPARE(pts[2].positionMm[0], 150.0);
        QCOMPARE(pts[2].positionMm[1], 210.0);
        QCOMPARE(pts[2].cubeSideLengthMm, 14.0);
        QCOMPARE(pts[2].imuAddress, quint8(0x52));
        QCOMPARE(pts[3].source, visualization::DisplayedPointSource::External);
        QVERIFY(pts[3].pointId >= 5001);

        // 2. Legacy Excel trackingpoint CSV format with trailing commas picks nearest vertex.
        const QString legacyCsvPath = directory.filePath("legacy.csv");
        {
            QFile csv(legacyCsvPath);
            QVERIFY(csv.open(QIODevice::WriteOnly));
            csv.write("ID,名称, X(mm), Y(mm), Z(mm),,,,,,,\n"
                      "1,top-right,251,309,0,,,,,,,\n");
        }
        application::DisplayedPointImportResult summary;
        QString error;
        QVERIFY2(runtime.importDisplayedPointsFromCsv(legacyCsvPath, &summary, &error),
                 qPrintable(error));
        QCOMPARE(summary.importedCount, 1);
        QCOMPARE(summary.pickedPointCount, 1);
        QCOMPARE(runtime.displayedPoints().size(), 5);
        QCOMPARE(runtime.displayedPoints().last().pointId, vtkIdType(2));
        QCOMPARE(runtime.displayedPoints().last().label, QString("top-right"));

        // 3. Tolerance violation and invalid IMU roll back atomically without mutating state.
        const QString badTolPath = directory.filePath("bad_tol.csv");
        {
            QFile csv(badTolPath);
            QVERIFY(csv.open(QIODevice::WriteOnly));
            csv.write("source,x,y,z,max_distance\n"
                      "pick,999,999,0,5\n");
        }
        QVERIFY(!runtime.importDisplayedPointsFromCsv(badTolPath, &summary, &error));
        QVERIFY(!error.isEmpty());
        QCOMPARE(runtime.displayedPoints().size(), 5);

        const QString badImuPath = directory.filePath("bad_imu.csv");
        {
            QFile csv(badImuPath);
            QVERIFY(csv.open(QIODevice::WriteOnly));
            csv.write("id,source,x,y,z,imu\n"
                      "5010,external,150,210,0,0x99\n");
        }
        QVERIFY(!runtime.importDisplayedPointsFromCsv(badImuPath, &summary, &error));
        QVERIFY(!error.isEmpty());
        QCOMPARE(runtime.displayedPoints().size(), 5);
    }
};

QTEST_MAIN(WorkbenchMarkerTests)
#include "workbench_marker_tests.moc"
