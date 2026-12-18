#include "HelpDialog.h"

#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QPushButton>
#include <QTextBrowser>
#include <QVBoxLayout>

HelpDialog::HelpDialog(QWidget* parent)
    : QDialog(parent) {
    setWindowTitle(tr("Nwipe Hotplug Monitor — Help"));
    resize(760, 580);
    setMinimumSize(560, 420);

    auto* mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(14, 14, 14, 14);
    mainLayout->setSpacing(10);

    m_browser = new QTextBrowser(this);
    m_browser->setOpenExternalLinks(true);
    m_browser->setReadOnly(true);
    m_browser->setHtml(buildHelpHtml());
    m_browser->setStyleSheet(
        "QTextBrowser {"
        "  background-color: #111827;"
        "  color: #e5e7eb;"
        "  border: 1px solid #374151;"
        "  border-radius: 6px;"
        "  padding: 10px;"
        "  font-family: sans-serif;"
        "  font-size: 13px;"
        "}"
    );
    mainLayout->addWidget(m_browser, 1);

    auto* buttonRow = new QHBoxLayout();
    buttonRow->addStretch();

    m_closeButton = new QPushButton(tr("Close"), this);
    m_closeButton->setDefault(true);
    connect(m_closeButton, &QPushButton::clicked, this, &QDialog::accept);
    buttonRow->addWidget(m_closeButton);

    mainLayout->addLayout(buttonRow);
}

QString HelpDialog::buildHelpHtml() const {
    return QStringLiteral(R"html(
<html>
<head>
<style>
  h1 { color: #60a5fa; font-size: 20px; margin-top: 0; margin-bottom: 6px; }
  h2 { color: #93c5fd; font-size: 15px; margin-top: 18px; margin-bottom: 6px; border-bottom: 1px solid #374151; padding-bottom: 3px; }
  p  { line-height: 1.45; margin-top: 4px; margin-bottom: 8px; }
  ul, ol { margin-top: 4px; margin-bottom: 10px; padding-left: 22px; }
  li { margin-bottom: 4px; line-height: 1.4; }
  code { background-color: #1f2937; color: #f9fafb; padding: 1px 4px; border-radius: 3px; font-family: monospace; font-size: 12px; }
  .note { background-color: #1f2937; border-left: 3px solid #f59e0b; padding: 8px 12px; margin-top: 8px; margin-bottom: 8px; }
</style>
</head>
<body>

<h1>Nwipe Hotplug Monitor</h1>
<p>
  <strong>Nwipe Hotplug Monitor</strong> is a real-time Qt desktop dashboard for watching multiple
  network-connected servers running <strong>Nwipe Hotplug</strong> (ShredOS Parallel Nwipe Manager).
  Each server appears as a status cell in the grid, giving operators an at-a-glance view of active
  wipes, completed drives, failures, and offline hosts without needing to open separate terminals or
  browser tabs for every machine.
</p>

<h2>How It Works with Nwipe Hotplug</h2>
<p>
  Nwipe Hotplug runs on each wiping server and exposes a lightweight HTTP status endpoint
  (<code>/api/status</code>, typically on port <code>8080</code>). Nwipe Monitor periodically polls
  every configured server and parses:
</p>
<ul>
  <li>Server identity (hostname, port, UUID, and serial number).</li>
  <li>Aggregate drive counts: <strong>Wiping</strong>, <strong>Ready OK</strong> (succeeded), and <strong>Ready Failed</strong>.</li>
  <li>Per-bay drive details including bay identifier, capacity, model, serial number, and current status.</li>
</ul>
<p>
  Hovering over any server cell opens a floating callout tooltip with full drive-level details. You
  can also enable <strong>Pin Tooltip</strong> to keep the popup open and make its text selectable
  for copying drive serial numbers or UUIDs (press <code>Esc</code> or toggle Pin Tooltip to dismiss).
</p>

<h2>Primary Usage: Multi-Server Hot-Swap IT Environments</h2>
<p>
Nwipe Monitor is built specifically for high-throughput IT asset disposition (ITAD), workshops, and
data-center environments with banks of servers equipped with <strong>hot-swap drive bays</strong>.
In this workflow:
</p>
<ol>
<li>Boot your wiping servers into ShredOS / Nwipe Hotplug with their hot-swap backplanes populated.</li>
<li>Keep Nwipe Monitor open on a central workstation or wallboard screen.</li>
<li>Watch the server grid as drives are wiped in parallel across all machines.</li>
<li>
Use the color of each server cell to spot which machines need attention immediately:
<ul>
<li>
<span style="color: #f87171;"><strong>Red (Pulsing / Flashing):</strong></span>
<strong>Action required — swap drives.</strong> This stands out intentionally on the grid to
signal that drives are ready to be removed (either <strong>Ready OK</strong> or
<strong>Ready Failed</strong>). Walk straight to that server, pull the finished drives from
the bays, and slide in the next batch—Nwipe Hotplug automatically detects and begins wiping
newly inserted drives.
<em>(You can toggle the flashing animation on or off in <strong>File &rarr; Preferences</strong>.)</em>
</li>
<li>
<span style="color: #4ade80;"><strong>Green / Active:</strong></span>
One or more drives are currently being wiped. No intervention is needed.
</li>
<li>
<span style="color: #9ca3af;"><strong>Grey:</strong></span>
The server is idle (no drives currently wiping or waiting to swap) or offline/unreachable.
Hover over the cell to inspect its status details.
</li>
</ul>
</li>
</ol>
<div class="note">
<strong>Tip:</strong> By continuously watching for pulsing red cells, swapping finished drives
out, and feeding fresh drives in, a single operator can keep dozens of bays across multiple
servers running at full capacity while monitoring everything from one screen.
</div>

<h2>Setting Up Servers &amp; Running Subnet Scans</h2>
<p>
  To add or manage the servers shown in the grid, open <strong>Manage Servers</strong> from the toolbar
  or menu bar:
</p>
<ul>
  <li>
    <strong>Manual Entry:</strong> Enter a display name, hostname or IP address, and port (default
    <code>8080</code>) to add an individual server directly to the list.
  </li>
  <li>
    <strong>Subnet Scan:</strong> Enter an IP range or subnet and confirm the port number (default
    <code>8080</code>), then run a scan to automatically discover live Nwipe Hotplug hosts.
    <ul>
      <li>Ranges are limited to <strong>1024 addresses</strong> per scan.</li>
      <li>The scanner queries <code>/api/status</code> on each host and identifies compatible Nwipe Hotplug / ShredOS Parallel Nwipe Manager instances.</li>
      <li>Already-listed servers (matching IP and port) will not be duplicated and are excluded from the newly found count in the scan summary.</li>
    </ul>
  </li>
  <li>
    <strong>Troubleshooting Missed Servers:</strong> If a busy server is occasionally skipped during a scan, check that it is listening on the configured port (default <code>8080</code>), is not saturated by heavy disk I/O/CPU load during active wipes, and that the network/Wi-Fi link is not dropping packets under concurrent probes. Re-running the scan or adding the host manually by IP will pick it up.
  </li>
</ul>

</body>
</html>
)html");
}
