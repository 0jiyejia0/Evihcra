// Native freedesktop opener for ordinary Brotli streams.
#include "evihcra/core.hpp"
#include <QApplication>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMimeDatabase>
#include <QPushButton>
#include <QUrl>
#include <QVBoxLayout>
#include <QtConcurrentRun>

namespace {
using namespace evihcra;
QString message(const char *key) {
    const auto locale = QLocale().name().section('_', 0, 0).toStdString();
    return QString::fromStdString(text(key, supported_language(locale) ? locale : "en"));
}
QString suggestedOutput(const QString &input) {
    const QFileInfo original(input);
    QString name = original.fileName();
    if (name.endsWith(".br", Qt::CaseInsensitive))
        name.chop(3);
    if (name.isEmpty() || name == original.fileName())
        name += ".out";
    const QDir folder = original.absoluteDir();
    QString candidate = folder.filePath(name);
    const QFileInfo parts(name);
    int index = 1;
    while (QFileInfo::exists(candidate)) {
        QString copy = parts.completeBaseName() + QStringLiteral(" (%1)").arg(index++);
        if (!parts.suffix().isEmpty())
            copy += "." + parts.suffix();
        candidate = folder.filePath(copy);
    }
    return candidate;
}
struct Result {
    std::uint64_t size = 0;
    QString error;
};
class OpenDialog final : public QDialog {
  public:
    explicit OpenDialog(const QString &path) : input(QFileInfo(path).absoluteFilePath()) {
        setWindowTitle(QFileInfo(input).fileName() + QStringLiteral(" — Bloatli"));
        auto *layout = new QVBoxLayout(this);
        auto *name = new QLabel(QFileInfo(input).fileName(), this);
        name->setTextFormat(Qt::PlainText);
        layout->addWidget(name);
        auto *outputLabel = new QLabel(message("bloatli_save_as"), this);
        layout->addWidget(outputLabel);
        auto *row = new QHBoxLayout;
        layout->addLayout(row);
        output = new QLineEdit(suggestedOutput(input), this);
        outputLabel->setBuddy(output);
        row->addWidget(output);
        browse = new QPushButton(QStringLiteral("…"), this);
        browse->setAccessibleName(message("bloatli_save_as"));
        row->addWidget(browse);
        connect(browse, &QPushButton::clicked, this, [this] {
            auto selected =
                QFileDialog::getSaveFileName(this, message("bloatli_save_as"), output->text(), {},
                                             nullptr, QFileDialog::DontConfirmOverwrite);
            if (!selected.isEmpty())
                output->setText(selected);
        });
        status = new QLabel(this);
        status->setTextFormat(Qt::PlainText);
        status->setWordWrap(true);
        layout->addWidget(status);
        auto *buttons = new QDialogButtonBox(this);
        save = buttons->addButton(message("bloatli_decode"), QDialogButtonBox::ActionRole);
        openTar = buttons->addButton(message("bloatli_open_tar"), QDialogButtonBox::ActionRole);
        openTar->hide();
        buttons->addButton(QDialogButtonBox::Close);
        layout->addWidget(buttons);
        connect(buttons, &QDialogButtonBox::rejected, this, &OpenDialog::reject);
        connect(save, &QPushButton::clicked, this, &OpenDialog::decode);
        connect(openTar, &QPushButton::clicked, this, [this] {
            if (!QDesktopServices::openUrl(QUrl::fromLocalFile(saved)))
                status->setText(message("read"));
        });
        connect(&watcher, &QFutureWatcher<Result>::finished, this, [this] {
            const Result result = watcher.result();
            if (closing) {
                QDialog::reject();
                return;
            }
            const bool success = result.error.isEmpty();
            status->setText(success ? message("bloatli_decoded") +
                                          QStringLiteral(" · %1 B").arg(result.size)
                                    : result.error);
            output->setEnabled(!success);
            browse->setEnabled(!success);
            save->setEnabled(!success);
            if (success && input.endsWith(".tar.br", Qt::CaseInsensitive) &&
                saved.endsWith(".tar", Qt::CaseInsensitive) &&
                QMimeDatabase()
                    .mimeTypeForFile(saved, QMimeDatabase::MatchContent)
                    .inherits("application/x-tar"))
                openTar->show();
        });
        resize(520, sizeHint().height());
    }
    ~OpenDialog() override {
        cancelled = true;
        watcher.waitForFinished();
    }
    void reject() override {
        if (watcher.isRunning()) {
            closing = true;
            cancelled = true;
            return;
        }
        QDialog::reject();
    }

  private:
    void decode() {
        if (output->text().isEmpty())
            return;
        saved = QFileInfo(output->text()).absoluteFilePath();
        output->setEnabled(false);
        save->setEnabled(false);
        browse->setEnabled(false);
        status->setText(message("bloatli_decode") + QStringLiteral("…"));
        const auto src = fs::path(QFile::encodeName(input).toStdString());
        const auto dst = fs::path(QFile::encodeName(saved).toStdString());
        watcher.setFuture(QtConcurrent::run([this, src, dst]() -> Result {
            try {
                return {decode_bloatli(src, dst, {&cancelled, {}}).output_bytes, {}};
            } catch (const Error &e) {
                return {0, message(e.key.c_str())};
            } catch (const std::exception &e) {
                return {0, QString::fromLocal8Bit(e.what())};
            }
        }));
    }
    QString input, saved;
    QLineEdit *output;
    QLabel *status;
    QPushButton *save, *browse, *openTar;
    std::atomic_bool cancelled{false};
    bool closing = false;
    QFutureWatcher<Result> watcher;
};
} // namespace
int main(int argc, char **argv) {
    QApplication app(argc, argv);
    QApplication::setApplicationName("Bloatli");
    QApplication::setDesktopFileName("com.henglie.Evihcra.Bloatli");
    QString input = app.arguments().value(1);
    if (input.isEmpty())
        input = QFileDialog::getOpenFileName(nullptr, QStringLiteral("Bloatli"), {},
                                             QStringLiteral("Brotli (*.br);;*"));
    if (input.isEmpty())
        return 0;
    OpenDialog dialog(input);
    dialog.show();
    return app.exec();
}
