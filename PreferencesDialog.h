#pragma once

#include <QDialog>

class QRadioButton;

class PreferencesDialog : public QDialog {
    Q_OBJECT

public:
    explicit PreferencesDialog(bool flashSwapServers, QWidget* parent = nullptr);
    bool flashSwapServers() const;

private:
    QRadioButton* m_flashRadio = nullptr;
};
