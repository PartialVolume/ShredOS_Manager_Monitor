#include "PreferencesDialog.h"

#include <QDialogButtonBox>
#include <QRadioButton>
#include <QVBoxLayout>
#include <Qt>

PreferencesDialog::PreferencesDialog(bool flashSwapServers, QWidget* parent)
    : QDialog(parent) {
    setWindowTitle("Preferences");
    setModal(true);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(16, 14, 16, 14);
    layout->setSpacing(12);

    m_flashRadio = new QRadioButton("Flash 'red' servers that need drives swapped", this);
    m_flashRadio->setChecked(flashSwapServers);
    layout->addWidget(m_flashRadio);

    auto* buttons = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel,
        Qt::Horizontal,
        this
    );
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);
}

bool PreferencesDialog::flashSwapServers() const {
    return m_flashRadio && m_flashRadio->isChecked();
}
