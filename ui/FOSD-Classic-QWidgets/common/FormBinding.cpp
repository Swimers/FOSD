#include "FOSD-Classic-QWidgets/common/FormBinding.h"
#include "FOSD-Classic-QWidgets/controls/switchcontrol.h"
#include <QAbstractButton>
#include <QAbstractSlider>
#include <QAction>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMainWindow>
#include <QPlainTextEdit>
#include <QScrollBar>
#include <QTextEdit>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStandardItemModel>
#include <QStatusBar>
#include <QToolTip>
#include <QTableView>
#include <QTableWidget>

namespace fosd {
namespace ui {
namespace classic {
namespace {
bool named(const QObject *object) {
    return !object->objectName().isEmpty() && !object->objectName().startsWith("qt_");
}
} // namespace

FormBinding::FormBinding(PanelId panel, QWidget *widget, QObject *parent)
    : ViewEvents(parent), m_panel(panel), m_widget(widget) {
    widget->setProperty("fosdPanelRoot", true);

    for (auto *button : widget->findChildren<QAbstractButton *>())
        if (named(button))
            connect(button, &QAbstractButton::clicked, this, &FormBinding::relay);
    for (auto *action : widget->findChildren<QAction *>())
        if (named(action))
            connect(action, &QAction::triggered, this, &FormBinding::relay);
    for (auto *combo : widget->findChildren<QComboBox *>())
        if (named(combo))
            connect(combo, QOverload<int>::of(&QComboBox::activated), this, &FormBinding::relay);
    for (auto *edit : widget->findChildren<QLineEdit *>())
        if (edit->objectName().startsWith("le_MapRange") && !edit->isReadOnly())
            connect(edit, &QLineEdit::editingFinished, this, &FormBinding::relay);
    for (auto *spin : widget->findChildren<QAbstractSpinBox *>())
        if (named(spin))
            connect(spin, &QAbstractSpinBox::editingFinished, this, &FormBinding::relay);
    for (auto *slider : widget->findChildren<QAbstractSlider *>())
        if (named(slider))
            connect(slider, &QAbstractSlider::valueChanged, this, &FormBinding::relay);
    for (auto *toggle : widget->findChildren<SwitchControl *>())
        connect(toggle, &SwitchControl::toggled, this, &FormBinding::relay);
    for (auto *box : widget->findChildren<QDialogButtonBox *>()) {
        connect(box, &QDialogButtonBox::accepted, this, &FormBinding::accepted);
        connect(box, &QDialogButtonBox::rejected, this, &FormBinding::rejected);
    }
}

bool FormBinding::owns(const QObject *object) const {
    for (const QObject *parent = object; parent; parent = parent->parent()) {
        if (parent == m_widget.data())
            return true;
        if (parent->property("fosdPanelRoot").toBool())
            return false;
    }
    return false;
}

void FormBinding::relay() {
    if (sender() && named(sender()) && owns(sender()))
        emit actionTriggered(m_panel, sender()->objectName());
}

void FormBinding::accepted() {
    emit actionTriggered(m_panel, QStringLiteral("accepted"));
}

void FormBinding::rejected() {
    emit actionTriggered(m_panel, QStringLiteral("rejected"));
}

QVariantMap FormBinding::values() const {
    QVariantMap fields;
    if (!m_widget)
        return fields;
    for (auto *edit : m_widget->findChildren<QLineEdit *>())
        if (owns(edit) && named(edit) && !edit->isReadOnly())
            fields[edit->objectName()] = edit->text();
    for (auto *edit : m_widget->findChildren<QPlainTextEdit *>())
        if (owns(edit) && named(edit) && !edit->isReadOnly())
            fields[edit->objectName()] = edit->toPlainText();
    for (auto *edit : m_widget->findChildren<QTextEdit *>())
        if (owns(edit) && named(edit) && !edit->isReadOnly())
            fields[edit->objectName()] = edit->toPlainText();
    for (auto *combo : m_widget->findChildren<QComboBox *>()) {
        if (!owns(combo) || !named(combo))
            continue;
        QVariantMap value;
        value["index"] = combo->currentIndex();
        value["text"] = combo->currentText();
        value["data"] = combo->currentData();
        fields[combo->objectName()] = value;
    }
    for (auto *button : m_widget->findChildren<QAbstractButton *>())
        if (owns(button) && named(button) && button->isCheckable())
            fields[button->objectName()] = button->isChecked();
    for (auto *spin : m_widget->findChildren<QSpinBox *>())
        if (owns(spin) && named(spin))
            fields[spin->objectName()] = spin->value();
    for (auto *spin : m_widget->findChildren<QDoubleSpinBox *>())
        if (owns(spin) && named(spin))
            fields[spin->objectName()] = spin->value();
    for (auto *toggle : m_widget->findChildren<SwitchControl *>())
        if (owns(toggle))
            fields[toggle->objectName()] = toggle->isToggled();
    for (auto *slider : m_widget->findChildren<QAbstractSlider *>())
        if (owns(slider) && named(slider))
            fields[slider->objectName()] = slider->value();
    for (auto *table : m_widget->findChildren<QTableView *>()) {
        if (!owns(table) || !named(table) || !table->selectionModel())
            continue;
        QVariantList selected;
        for (const auto &index : table->selectionModel()->selectedRows())
            selected.append(index.row());
        fields[table->objectName() + ".selectedRows"] = selected;
    }
    return fields;
}

void FormBinding::applyFields(const QVariantMap &fields) {
    if (!m_widget)
        return;
        
    for (auto it = fields.constBegin(); it != fields.constEnd(); ++it) {
        if (it.key() == "_status") {
            showStatus(it.value().toString());
            continue;
        }
        const bool enabledProperty = it.key().endsWith(".enabled");
        const bool visibleProperty = it.key().endsWith(".visible");
        const bool maxProperty = it.key().endsWith(".maximum");
        const QString objectName = enabledProperty || visibleProperty || maxProperty
                                       ? it.key().left(it.key().lastIndexOf('.'))
                                       : it.key();
        QObject *object = nullptr;
        for (auto *candidate : m_widget->findChildren<QObject *>(objectName))
            if (owns(candidate)) {
                object = candidate;
                break;
            }
        if (!object)
            continue;
        if (enabledProperty || visibleProperty) {
            object->setProperty(enabledProperty ? "enabled" : "visible", it.value().toBool());
            continue;
        }
        if (maxProperty) {
            QSignalBlocker block(object);
            object->setProperty("maximum", it.value().toInt());
            continue;
        }
        QSignalBlocker block(object);
        const auto value = it.value();
        if (auto *combo = qobject_cast<QComboBox *>(object)) {
            const auto data = value.toMap();
            const auto previous = combo->currentText();
            if (data.contains("items")) {
                const auto newItems = data["items"].toStringList();
                bool itemsChanged = combo->count() != newItems.size();
                if (!itemsChanged) {
                    for (int i = 0; i < newItems.size(); ++i) {
                        if (combo->itemText(i) != newItems[i]) {
                            itemsChanged = true;
                            break;
                        }
                    }
                }
                if (itemsChanged) {
                    combo->clear();
                    combo->addItems(newItems);
                }
                const auto itemData = data.value("data").toList();
                for (int i = 0; i < itemData.size() && i < combo->count(); ++i)
                    combo->setItemData(i, itemData[i]);
            }
            if (data.contains("dataValue"))
                combo->setCurrentIndex(combo->findData(data["dataValue"]));
            else if (data.contains("index"))
                combo->setCurrentIndex(data["index"].toInt());
            else if (data.contains("text"))
                combo->setCurrentText(data["text"].toString());
            else if (combo->findText(previous) >= 0)
                combo->setCurrentText(previous);
        } else if (auto *status = qobject_cast<QStatusBar *>(object))
            status->showMessage(value.toString());
        else if (auto *edit = qobject_cast<QLineEdit *>(object))
            edit->setText(value.toString());
        else if (auto *edit = qobject_cast<QPlainTextEdit *>(object)) {
            if (value.typeId() == QMetaType::QVariantMap && value.toMap().contains("append"))
                edit->appendPlainText(value.toMap().value("append").toString());
            else
                edit->setPlainText(value.toString());
        }
        else if (auto *edit = qobject_cast<QTextEdit *>(object))
            edit->setPlainText(value.toString());
        else if (auto *action = qobject_cast<QAction *>(object)) {
            if (action->isCheckable())
                action->setChecked(value.toBool());
        } else if (auto *label = qobject_cast<QLabel *>(object))
            label->setText(value.toString());
        else if (auto *button = qobject_cast<QAbstractButton *>(object)) {
            if (value.typeId() == QMetaType::Bool && button->isCheckable())
                button->setChecked(value.toBool());
            else
                button->setText(value.toString());
        } else if (auto *spin = qobject_cast<QSpinBox *>(object))
            spin->setValue(value.toInt());
        else if (auto *spin = qobject_cast<QDoubleSpinBox *>(object))
            spin->setValue(value.toDouble());
        else if (auto *toggle = qobject_cast<SwitchControl *>(object))
            toggle->setToggle(value.toBool());
        else if (auto *slider = qobject_cast<QAbstractSlider *>(object))
            slider->setValue(value.toInt());
        else if (auto *table = qobject_cast<QTableView *>(object)) {
            const auto data = value.toMap();
            const auto rows = data["rows"].toList();
            const auto headers = data["headers"].toStringList();
            const int vScroll = table->verticalScrollBar() ? table->verticalScrollBar()->value() : 0;
            const int hScroll = table->horizontalScrollBar() ? table->horizontalScrollBar()->value() : 0;
            if (auto *items = qobject_cast<QTableWidget *>(table)) {
                if (items->columnCount() != headers.size())
                    items->setColumnCount(headers.size());
                items->setHorizontalHeaderLabels(headers);
                if (items->rowCount() != rows.size())
                    items->setRowCount(rows.size());
                for (int row = 0; row < rows.size(); ++row) {
                    const auto cells = rows[row].toList();
                    for (int column = 0; column < cells.size() && column < headers.size(); ++column) {
                        const QString text = cells[column].toString();
                        if (auto *existing = items->item(row, column)) {
                            if (existing->text() != text)
                                existing->setText(text);
                        } else {
                            items->setItem(row, column, new QTableWidgetItem(text));
                        }
                    }
                }
            } else {
                auto *model = qobject_cast<QStandardItemModel *>(table->model());
                if (!model) {
                    model = new QStandardItemModel(table);
                    table->setModel(model);
                }
                if (model->columnCount() != headers.size())
                    model->setColumnCount(headers.size());
                bool headersChanged = false;
                for (int col = 0; col < headers.size(); ++col) {
                    auto *headerItem = model->horizontalHeaderItem(col);
                    if (!headerItem || headerItem->text() != headers[col]) {
                        headersChanged = true;
                        break;
                    }
                }
                if (headersChanged)
                    model->setHorizontalHeaderLabels(headers);
                if (model->rowCount() != rows.size())
                    model->setRowCount(rows.size());
                for (int row = 0; row < rows.size(); ++row) {
                    const auto cells = rows[row].toList();
                    for (int column = 0; column < cells.size() && column < headers.size(); ++column) {
                        const QString text = cells[column].toString();
                        if (auto *existing = model->item(row, column)) {
                            if (existing->text() != text)
                                existing->setText(text);
                        } else {
                            model->setItem(row, column, new QStandardItem(text));
                        }
                    }
                }
            }
            table->setEditTriggers(QAbstractItemView::NoEditTriggers);
            table->horizontalHeader()->setStretchLastSection(true);
            if (table->verticalScrollBar())
                table->verticalScrollBar()->setValue(qMin(vScroll, table->verticalScrollBar()->maximum()));
            if (table->horizontalScrollBar())
                table->horizontalScrollBar()->setValue(qMin(hScroll, table->horizontalScrollBar()->maximum()));
        }
    }
}

void FormBinding::clearSensitiveFields() {
    if (!m_widget)
        return;
    for (auto *edit : m_widget->findChildren<QLineEdit *>())
        if (owns(edit) && edit->echoMode() != QLineEdit::Normal) {
            QSignalBlocker block(edit);
            edit->clear();
        }
}

void FormBinding::showStatus(const QString &message) {
    if (!m_widget)
        return;
    m_widget->setProperty("presenterStatus", message);
    if (message.contains(QString::fromUtf8("失败")) || message.contains(QString::fromUtf8("置零")) || message.contains(QString::fromUtf8("已生效"))) QToolTip::showText(m_widget->mapToGlobal(QPoint(20,20)),message,m_widget);
}
} // namespace classic
} // namespace ui
} // namespace fosd
