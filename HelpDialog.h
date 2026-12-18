#pragma once

#include <QDialog>

class QTextBrowser;
class QPushButton;

class HelpDialog : public QDialog {
    Q_OBJECT

public:
    explicit HelpDialog(QWidget* parent = nullptr);

private:
    QString buildHelpHtml() const;

    QTextBrowser* m_browser = nullptr;
    QPushButton* m_closeButton = nullptr;
};