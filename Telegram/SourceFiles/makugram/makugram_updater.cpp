/*
This file is part of MakuGram,
a custom Telegram Desktop client fork.
*/
#include "makugram/makugram_updater.h"
#include "makugram/makugram_settings.h"
#include "makugram/makugram_lang.h"
#include "base/platform/base_platform_info.h"
#include "settings.h"
#include "core/application.h"
#include "core/launcher.h"

#include "ui/layers/generic_box.h"
#include "ui/widgets/labels.h"
#include "ui/widgets/buttons.h"
#include "ui/basic_click_handlers.h"
#include "lang/lang_keys.h"
#include "window/window_session_controller.h"
#include "styles/style_boxes.h"
#include "styles/style_layers.h"

#include <crl/crl_async.h>
#include <crl/crl_on_main.h>

#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QJsonArray>
#include <QtCore/QCryptographicHash>
#include <QtCore/QTemporaryDir>
#include <QtCore/QRegularExpression>
#include <QtCore/QtEndian>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QDir>
#include <QtCore/QDirIterator>
#include <QtCore/QProcess>
#include <QtCore/QPointer>
#include <QtCore/QSysInfo>
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkRequest>
#include <QtNetwork/QNetworkReply>

#ifdef Q_OS_WIN
#include <windows.h>
#include <shellapi.h>
#endif

namespace MakuGram {

void CleanOldUpdateFiles() {
	const auto oldExe = cExeDir() + cExeName() + u".old"_q;
	if (QFile::exists(oldExe)) {
		QFile::remove(oldExe);
	}
	const auto updateDir = cWorkingDir() + u"tupdates/makugram"_q;
	if (QDir(updateDir).exists()) {
		QDir(updateDir).removeRecursively();
	}
	const auto flagPath = cWorkingDir() + u"tupdates/makugram_updating.flag"_q;
	if (QFile::exists(flagPath)) {
		QFile::remove(flagPath);
	}
}

namespace {

struct VersionParts {
	int major = 0;
	int minor = 0;
	int patch = 0;

	bool operator<(const VersionParts &other) const {
		if (major != other.major) return major < other.major;
		if (minor != other.minor) return minor < other.minor;
		return patch < other.patch;
	}
};

VersionParts ParseVersion(QString tag) {
	tag = tag.trimmed();
	if (tag.startsWith('v', Qt::CaseInsensitive)) {
		tag = tag.mid(1);
	}
	const auto parts = tag.split('.');
	VersionParts result;
	if (!parts.isEmpty()) result.major = parts[0].toInt();
	if (parts.size() > 1) result.minor = parts[1].toInt();
	if (parts.size() > 2) result.patch = parts[2].toInt();
	return result;
}

struct ReleaseAsset {
	QString name;
	QString url;
	qint64 size = 0;
	QByteArray digest;
};

struct ReleaseInfo {
	QString tag;
	QString name;
	QString body;
	QString htmlUrl;
	ReleaseAsset asset;
};

#ifdef Q_OS_WIN
bool IsWindowsClient(const QString &path) {
	QFile file(path);
	if (!file.open(QIODevice::ReadOnly) || file.size() < 64) {
		return false;
	}
	const auto header = file.read(64);
	if (header.size() != 64 || !header.startsWith("MZ")) {
		return false;
	}
	const auto offset = qFromLittleEndian<quint32>(header.constData() + 60);
	if (!file.seek(offset)) return false;
	const auto pe = file.read(26);
	return pe.size() == 26
		&& pe.startsWith(QByteArray("PE\0\0", 4))
		&& qFromLittleEndian<quint16>(pe.constData() + 4) == 0x8664 // AMD64
		&& qFromLittleEndian<quint16>(pe.constData() + 24) == 0x20b; // PE32+
}

bool ApplyUpdateAndRestart(const QString &newExePath, QString *outError = nullptr) {
	const auto currentExe = cExeDir() + cExeName();
	const auto oldExe = currentExe + u".old"_q;
	const auto modulesSrc = QFileInfo(newExePath).dir().filePath(u"modules"_q);
	const auto hasModulesSrc = QDir(modulesSrc).exists();
	const auto modulesDst = cExeDir() + u"modules"_q;
	const auto updateDir = cWorkingDir() + u"tupdates/makugram"_q;

	// 1. Remove previous .old if exists
	SetFileAttributesW(reinterpret_cast<const wchar_t*>(currentExe.utf16()), FILE_ATTRIBUTE_NORMAL);
	if (QFile::exists(oldExe)) {
		SetFileAttributesW(reinterpret_cast<const wchar_t*>(oldExe.utf16()), FILE_ATTRIBUTE_NORMAL);
		QFile::remove(oldExe);
	}

	// 2. Try direct rename (succeeds in portable / writable folders)
	if (QFile::rename(currentExe, oldExe)) {
		bool placed = false;
		if (QFile::rename(newExePath, currentExe)) {
			placed = true;
		} else if (QFile::copy(newExePath, currentExe)) {
			placed = true;
		}

		if (placed) {
			if (hasModulesSrc) {
				QDir().mkpath(modulesDst);
				QDirIterator modIt(modulesSrc, QDir::Files, QDirIterator::Subdirectories);
				while (modIt.hasNext()) {
					const auto srcFile = modIt.next();
					const auto rel = QDir(modulesSrc).relativeFilePath(srcFile);
					const auto targetPath = modulesDst + u"/"_q + rel;
					QDir().mkpath(QFileInfo(targetPath).dir().absolutePath());
					QFile::remove(targetPath);
					QFile::copy(srcFile, targetPath);
				}
			}
			QDir(updateDir).removeRecursively();

			const auto psEscape = [](QString s) {
				return s.replace(u"'"_q, u"''"_q);
			};
			const auto nativeOld = psEscape(QDir::toNativeSeparators(oldExe));
			QProcess::startDetached(
				u"powershell.exe"_q,
				{
					u"-NoProfile"_q,
					u"-NonInteractive"_q,
					u"-WindowStyle"_q,
					u"Hidden"_q,
					u"-Command"_q,
					QString("for ($i=0; $i -lt 30; $i++) { Start-Sleep -Seconds 1; if (!(Test-Path -LiteralPath '%1')) { break }; Remove-Item -LiteralPath '%1' -Force -ErrorAction SilentlyContinue; if (!(Test-Path -LiteralPath '%1')) { break } }").arg(nativeOld),
				});
			cSetRestarting(true);
			cSetRestartingToSettings(false);
			Core::Quit();
			return true;
		} else {
			QFile::rename(oldExe, currentExe);
		}
	}

	// 3. Fallback: if running from Program Files without admin rights, elevate via UAC PowerShell.
	// Relaunch is performed by a detached non-elevated PowerShell watcher started by this
	// non-elevated process, so the updated MakuGramR.exe never inherits an admin token.
	const auto psEscape = [](QString s) {
		return s.replace(u"'"_q, u"''"_q);
	};
	const auto encodePsScript = [](const QString &script) {
		const auto utf16 = script.toStdWString();
		const auto bytes = QByteArray(
			reinterpret_cast<const char*>(utf16.data()),
			int(utf16.size() * sizeof(wchar_t)));
		return QString::fromLatin1(bytes.toBase64());
	};
	const auto psExePath = []() {
		const auto sysPs = u"C:\\Windows\\System32\\WindowsPowerShell\\v1.0\\powershell.exe"_q;
		return QFile::exists(sysPs) ? sysPs : u"powershell.exe"_q;
	}();

	const auto tupdatesRoot = cWorkingDir() + u"tupdates/"_q;
	QDir().mkpath(tupdatesRoot);
	const auto flagPath = tupdatesRoot + u"makugram_updating.flag"_q;
	{
		QFile flagFile(flagPath);
		if (!flagFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
			if (outError) {
				*outError = Tr::Get(
					u"Не удалось создать временный файл обновления."_q,
					u"Failed to create temporary update flag file."_q);
			}
			return false;
		}
		flagFile.write("1");
	}

	const auto nativeCurrent = psEscape(QDir::toNativeSeparators(currentExe));
	const auto nativeOld = psEscape(QDir::toNativeSeparators(oldExe));
	const auto nativeNew = psEscape(QDir::toNativeSeparators(newExePath));
	const auto nativeModulesSrc = psEscape(QDir::toNativeSeparators(modulesSrc));
	const auto nativeModulesDst = psEscape(QDir::toNativeSeparators(modulesDst));
	const auto nativeUpdateDir = psEscape(QDir::toNativeSeparators(updateDir));
	const auto nativeFlag = psEscape(QDir::toNativeSeparators(flagPath));

	QString modulesStep;
	if (hasModulesSrc) {
		modulesStep = QString(
			"if (Test-Path -LiteralPath '%1') { "
			"New-Item -ItemType Directory -Path '%2' -Force | Out-Null; "
			"Copy-Item -Path (Join-Path '%1' '*') -Destination '%2' -Recurse -Force -ErrorAction SilentlyContinue "
			"}; ")
			.arg(nativeModulesSrc)
			.arg(nativeModulesDst);
	}

	const auto elevatedScript = QString(
		"$flag = '%7'; "
		"try { "
		"for ($i = 0; $i -lt 50; $i++) { "
		"if (!(Get-Process -Id %1 -ErrorAction SilentlyContinue)) { break }; "
		"Start-Sleep -Milliseconds 200 "
		"}; "
		"if (Get-Process -Id %1 -ErrorAction SilentlyContinue) { "
		"Stop-Process -Id %1 -Force -ErrorAction SilentlyContinue; "
		"Start-Sleep -Milliseconds 300 "
		"}; "
		"$movedOld = $false; "
		"for ($i = 0; $i -lt 15; $i++) { "
		"if (Test-Path -LiteralPath '%3') { Remove-Item -LiteralPath '%3' -Force -ErrorAction SilentlyContinue }; "
		"try { "
		"Move-Item -LiteralPath '%2' -Destination '%3' -Force -ErrorAction Stop; "
		"$movedOld = $true; break "
		"} catch { "
		"if ($i -eq 14) { throw }; "
		"Start-Sleep -Milliseconds 300 "
		"} "
		"}; "
		"$copiedNew = $false; "
		"for ($i = 0; $i -lt 15; $i++) { "
		"try { "
		"Copy-Item -LiteralPath '%4' -Destination '%2' -Force -ErrorAction Stop; "
		"$copiedNew = $true; break "
		"} catch { "
		"if ($i -eq 14) { "
		"if ($movedOld -and !(Test-Path -LiteralPath '%2') -and (Test-Path -LiteralPath '%3')) { "
		"Move-Item -LiteralPath '%3' -Destination '%2' -Force -ErrorAction SilentlyContinue "
		"}; "
		"throw "
		"}; "
		"Start-Sleep -Milliseconds 300 "
		"} "
		"}; "
		"if ($copiedNew) { "
		"%5"
		"for ($i = 0; $i -lt 5; $i++) { "
		"if (!(Test-Path -LiteralPath '%3')) { break }; "
		"Remove-Item -LiteralPath '%3' -Force -ErrorAction SilentlyContinue; "
		"Start-Sleep -Milliseconds 200 "
		"}; "
		"if (Test-Path -LiteralPath '%6') { Remove-Item -LiteralPath '%6' -Recurse -Force -ErrorAction SilentlyContinue } "
		"} "
		"} finally { "
		"if (Test-Path -LiteralPath $flag) { Remove-Item -LiteralPath $flag -Force -ErrorAction SilentlyContinue } "
		"}")
		.arg(quint64(GetCurrentProcessId()))
		.arg(nativeCurrent)
		.arg(nativeOld)
		.arg(nativeNew)
		.arg(modulesStep)
		.arg(nativeUpdateDir)
		.arg(nativeFlag);

	const auto elevatedArgs = QString("-NoProfile -NonInteractive -WindowStyle Hidden -EncodedCommand %1")
		.arg(encodePsScript(elevatedScript))
		.toStdWString();
	const auto psExeW = psExePath.toStdWString();

	SHELLEXECUTEINFOW sei = { sizeof(sei) };
	sei.fMask = SEE_MASK_FLAG_NO_UI;
	sei.lpVerb = L"runas";
	sei.lpFile = psExeW.c_str();
	sei.lpParameters = elevatedArgs.c_str();
	sei.nShow = SW_HIDE;

	if (ShellExecuteExW(&sei)) {
		const auto stripTrailingSlash = [](QString p) {
			while (p.size() > 3 && (p.endsWith('\\') || p.endsWith('/'))) {
				p.chop(1);
			}
			return p;
		};
		QString launchArgs = u"-noupdate"_q;
		if (Core::Launcher::Instance().customWorkingDir()) {
			const auto workDirClean = stripTrailingSlash(QDir::toNativeSeparators(cWorkingDir()));
			launchArgs += QString(" -workdir \"%1\"").arg(workDirClean);
		}
		if (cDataFile() != u"data"_q) {
			launchArgs += QString(" -key \"%1\"").arg(cDataFile());
		}

		const auto relaunchScript = QString(
			"$flag = '%1'; "
			"for ($i = 0; $i -lt 300; $i++) { "
			"if (!(Test-Path -LiteralPath $flag)) { break }; "
			"Start-Sleep -Milliseconds 200 "
			"}; "
			"if (Test-Path -LiteralPath $flag) { Remove-Item -LiteralPath $flag -Force -ErrorAction SilentlyContinue }; "
			"$psi = New-Object System.Diagnostics.ProcessStartInfo; "
			"$psi.FileName = '%2'; "
			"$psi.WorkingDirectory = '%3'; "
			"$psi.Arguments = '%4'; "
			"$psi.UseShellExecute = $true; "
			"[System.Diagnostics.Process]::Start($psi) | Out-Null")
			.arg(nativeFlag)
			.arg(nativeCurrent)
			.arg(psEscape(stripTrailingSlash(QDir::toNativeSeparators(cExeDir()))))
			.arg(psEscape(launchArgs));

		QProcess::startDetached(
			psExePath,
			{
				u"-NoProfile"_q,
				u"-NonInteractive"_q,
				u"-WindowStyle"_q,
				u"Hidden"_q,
				u"-EncodedCommand"_q,
				encodePsScript(relaunchScript),
			});

		cSetRestarting(false);
		Core::Quit();
		return true;
	}

	QFile::remove(flagPath);

	if (outError) {
		*outError = Tr::Get(
			u"Не удалось обновить MakuGramR.exe (нет прав доступа)."_q,
			u"Failed to update MakuGramR.exe (access denied)."_q);
	}
	return false;
}

#endif // Q_OS_WIN

struct DownloadSession {
	QPointer<QNetworkReply> reply;
	std::unique_ptr<QTemporaryDir> stage;
	std::unique_ptr<QFile> file;
	QCryptographicHash hash{ QCryptographicHash::Sha256 };
	bool writeFailed = false;
	QString downloadPath;
	QString extractedExePath;
	bool isZip = false;
	bool readyToRestart = false;
};

class UpdateManager final : public QObject {
public:
	static UpdateManager &instance() {
		static UpdateManager mgr;
		return mgr;
	}

	void check(base::weak_ptr<Window::SessionController> weakController, bool silent) {
		const auto oldExe = cExeDir() + cExeName() + u".old"_q;
		if (QFile::exists(oldExe)) {
			QFile::remove(oldExe);
		}

		if (_inProgress) {
			if (!silent) {
				if (const auto controller = weakController.get()) {
					controller->showToast(Tr::Get(
						u"Проверка обновлений уже выполняется..."_q,
						u"Update check is already in progress..."_q));
				}
			}
			return;
		}
		_inProgress = true;

		if (!_network) {
			_network = std::make_unique<QNetworkAccessManager>(this);
		}

		const auto repo = QString::fromLatin1(kGitHubRepo);
		const auto url = QUrl(u"https://api.github.com/repos/%1/releases/latest"_q.arg(repo));
		auto request = QNetworkRequest(url);
		request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
		request.setRawHeader("User-Agent", "MakuGramR-App");
		request.setRawHeader("Accept", "application/vnd.github.v3+json");

		const auto reply = _network->get(request);
		connect(reply, &QNetworkReply::finished, this, [=]() {
			_inProgress = false;
			reply->deleteLater();

			const auto controller = weakController.get();

			if (reply->error() != QNetworkReply::NoError) {
				if (!silent && controller) {
					controller->showToast(Tr::Get(
						u"Не удалось проверить обновления. Проверьте соединение с интернетом."_q,
						u"Failed to check for updates. Check your internet connection."_q));
				}
				return;
			}

			const auto data = reply->readAll();
			QJsonParseError parseError;
			const auto doc = QJsonDocument::fromJson(data, &parseError);
			if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
				if (!silent && controller) {
					controller->showToast(Tr::Get(
						u"Ошибка обработки ответа от GitHub."_q,
						u"Error parsing response from GitHub."_q));
				}
				return;
			}

			const auto obj = doc.object();

			ReleaseInfo info;
			info.tag = obj.value(u"tag_name"_q).toString();
			info.name = obj.value(u"name"_q).toString();
			info.htmlUrl = obj.value(u"html_url"_q).toString();
			info.body = obj.value(u"body"_q).toString();

			const auto assets = obj.value(u"assets"_q).toArray();

			QStringList packages;
#if defined(Q_OS_WIN)
			packages = { u"MakuGramR-Desktop-win-x64.zip"_q, u"MakuGramR-win-x64.zip"_q,
				u"MakuGramR-0-win-x64.zip"_q, u"MakuGramR-portable.zip"_q, u"MakuGram-portable.zip"_q,
				u"MakuGramR.exe"_q, u"MakuGram.exe"_q, u"Telegram.exe"_q };
#elif defined(Q_OS_MAC)
			packages = { u"MakuGramR-macos-%1.zip"_q.arg(QSysInfo::buildCpuArchitecture()) };
#elif defined(Q_OS_LINUX)
			if (QSysInfo::buildCpuArchitecture() == u"x86_64"_q) {
				packages = { u"MakuGramR-linux-x64.txz"_q, u"MakuGramR-linux-x64.tar.xz"_q,
					u"MakuGramR-linux-x64.tar.gz"_q, u"MakuGramR-linux-x64.AppImage"_q };
			}
#endif
			for (const auto &name : packages) {
				for (const auto &value : assets) {
					const auto asset = value.toObject();
					if (asset.value(u"name"_q).toString() == name) {
						info.asset = {
							name,
							asset.value(u"browser_download_url"_q).toString(),
							asset.value(u"size"_q).toVariant().toLongLong(),
							asset.value(u"digest"_q).toString().toLatin1(),
						};
						break;
					}
				}
				if (!info.asset.url.isEmpty()) break;
			}

			const auto currentVer = ParseVersion(kVersion);
			const auto latestVer = ParseVersion(info.tag);

			int tagBuild = 0;
			static const auto buildRegex = QRegularExpression(u"-b(\\d+)"_q);
			const auto match = buildRegex.match(info.tag);
			if (match.hasMatch()) {
				tagBuild = match.captured(1).toInt();
			}

			if ((currentVer < latestVer) || (tagBuild > kBuildNumber)) {
				if (controller) {
					showUpdateBox(controller, info);
				}
			} else {
				if (!silent && controller) {
					controller->showToast(Tr::Get(
						QString::fromUtf8("У вас установлена последняя версия MakuGramR (v%1, сборка #%2)").arg(kVersion).arg(kBuildNumber),
						QString::fromUtf8("You have the latest version of MakuGramR (v%1, build #%2)").arg(kVersion).arg(kBuildNumber)));
				}
			}
		});
	}

private:
	void showUpdateBox(
			not_null<Window::SessionController*> controller,
			const ReleaseInfo &release) {
		controller->show(Box([=](not_null<Ui::GenericBox*> box) {
			box->setWidth(500);
			box->setTitle(Tr::Value(
				u"Доступно обновление MakuGramR!"_q,
				u"MakuGramR update available!"_q));

			QString versionInfo = Tr::Get(
				u"Найдена новая версия: %1 (текущая: v%2, сборка #%3)"_q,
				u"New version available: %1 (current: v%2, build #%3)"_q
			).arg(release.tag.startsWith('v') ? release.tag : ("v" + release.tag)).arg(kVersion).arg(kBuildNumber);

			if (!release.name.isEmpty() && release.name != release.tag) {
				versionInfo += u"\n"_q + release.name;
			}
			if (release.asset.size > 0) {
				const auto mb = double(release.asset.size) / (1024.0 * 1024.0);
				versionInfo += u"\n"_q + Tr::Get(
					QString::fromUtf8("Размер обновления: ~%1 МБ").arg(QString::number(mb, 'f', 1)),
					QString::fromUtf8("Update size: ~%1 MB").arg(QString::number(mb, 'f', 1)));
			}

			box->addRow(
				object_ptr<Ui::FlatLabel>(
					box,
					versionInfo,
					st::boxLabel),
				st::boxRowPadding);

			if (!release.body.trimmed().isEmpty()) {
				const auto cleanBody = release.body.left(350)
					+ (release.body.length() > 350 ? u"..."_q : QString());
				box->addRow(
					object_ptr<Ui::FlatLabel>(
						box,
						cleanBody,
						st::boxDividerLabel),
					st::boxRowPadding);
			}

			const auto statusLabel = box->addRow(
				object_ptr<Ui::FlatLabel>(
					box,
					QString(),
					st::boxDividerLabel),
				st::boxRowPadding);
			statusLabel->hide();

			const auto weakStatus = QPointer<Ui::FlatLabel>(statusLabel);
			const auto session = std::make_shared<DownloadSession>();

			auto weakActionBtn = std::make_shared<QPointer<Ui::RoundButton>>();

			const auto actionBtn = box->addButton(
				Platform::IsMac()
					? Tr::Value(u"Скачать обновление"_q, u"Download Update"_q)
					: Tr::Value(u"Скачать и обновить"_q, u"Download & Update"_q),
				[=]() {
					const auto btn = weakActionBtn ? weakActionBtn->data() : nullptr;
					const auto status = weakStatus.data();

#if defined(Q_OS_LINUX) || defined(Q_OS_WIN)
					if (session->readyToRestart) {
						if (btn) btn->setEnabled(false);
						if (status) {
							status->setText(Tr::Get(
								u"Применение обновления и перезапуск..."_q,
								u"Applying update and restarting..."_q));
							status->show();
						}
						const auto failed = [=](const QString &message) {
							if (const auto label = weakStatus.data()) {
								label->setText(message);
								label->show();
							}
							if (const auto button = weakActionBtn->data()) {
								button->setEnabled(true);
								button->setText(Tr::Value(u"Попробовать снова"_q, u"Try again"_q));
							}
						};
#ifdef Q_OS_LINUX
						const auto package = session->downloadPath;
						const auto target = cExeDir() + cExeName();
						crl::async([=] {
							QFile helper(u":/gui/update/install-linux.sh"_q);
							const auto ok = helper.open(QIODevice::ReadOnly)
								&& QProcess::execute(u"/bin/sh"_q, {
									u"-c"_q, QString::fromUtf8(helper.readAll()),
									u"makugram-update"_q, package, target }) == 0;
							crl::on_main([=] {
								// Keep the verified package alive even if its dialog closes.
								(void)session;
								if (ok) {
									cSetRestarting(true);
									cSetRestartingToSettings(false);
									Core::Quit();
								} else {
									failed(Tr::Get(
										u"Не удалось распаковать или установить обновление. Проверьте место на диске и права на папку клиента."_q,
										u"Could not unpack or install the update. Check free space and installation directory permissions."_q));
								}
							});
						});
#elif defined(Q_OS_WIN)
						QString errorMsg;
						if (!ApplyUpdateAndRestart(session->extractedExePath, &errorMsg)) {
							failed(errorMsg);
						} else {
							// The elevated installer may still need the staged files after exit.
							session->stage->setAutoRemove(false);
						}
#endif
						return;
					}
#endif

					// Fallback to browser if no direct download asset found
					if (release.asset.url.isEmpty()) {
						UrlClickHandler::Open(release.htmlUrl.isEmpty()
							? u"https://github.com/%1/releases/latest"_q.arg(kGitHubRepo)
							: release.htmlUrl);
						box->closeBox();
						return;
					}

					if (Platform::IsMac()) {
						UrlClickHandler::Open(release.asset.url);
						box->closeBox();
						return;
					}

					// Start in-app download!
					if (btn) {
						btn->setEnabled(false);
						btn->setText(Tr::Value(u"Загрузка..."_q, u"Downloading..."_q));
					}
					if (status) {
						status->setText(Tr::Get(
							u"Подключение к серверу обновлений..."_q,
							u"Connecting to update server..."_q));
						status->show();
					}

					const auto root = cWorkingDir() + u"tupdates/makugram/"_q;
					QDir().mkpath(root);
					session->stage = std::make_unique<QTemporaryDir>(root + u"download-XXXXXX"_q);
					const auto updateDir = session->stage->path() + u"/"_q;

					session->isZip = release.asset.name.endsWith(u".zip"_q, Qt::CaseInsensitive);
					session->downloadPath = updateDir + release.asset.name;

					session->writeFailed = false;
					session->hash.reset();
					session->file = std::make_unique<QFile>(session->downloadPath);
					if (!session->stage->isValid() || !session->file->open(QIODevice::WriteOnly)) {
						if (status) {
							status->setText(Tr::Get(
								u"Ошибка: не удалось создать временный файл."_q,
								u"Error: failed to create temporary file."_q));
						}
						if (btn) {
							btn->setEnabled(true);
							btn->setText(Tr::Value(u"Попробовать снова"_q, u"Try again"_q));
						}
						return;
					}

					auto request = QNetworkRequest(QUrl(release.asset.url));
					request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
					request.setRawHeader("User-Agent", "MakuGram-App");

					const auto reply = _network->get(request);
					session->reply = reply;

					const auto saveAvailable = [=] {
						const auto bytes = reply->readAll();
						if (session->file->write(bytes) != bytes.size()) {
							session->writeFailed = true;
						}
						session->hash.addData(bytes);
					};
					connect(reply, &QNetworkReply::readyRead, this, saveAvailable);

					connect(reply, &QNetworkReply::downloadProgress, this, [=](qint64 received, qint64 total) {
						if (const auto lbl = weakStatus.data()) {
							if (total > 0) {
								const auto mbRec = double(received) / (1024.0 * 1024.0);
								const auto mbTot = double(total) / (1024.0 * 1024.0);
								const auto pct = int((received * 100) / total);
								lbl->setText(Tr::Get(
									QString::fromUtf8("Загрузка: %1 / %2 МБ (%3%)")
										.arg(QString::number(mbRec, 'f', 1))
										.arg(QString::number(mbTot, 'f', 1))
										.arg(pct),
									QString::fromUtf8("Downloading: %1 / %2 MB (%3%)")
										.arg(QString::number(mbRec, 'f', 1))
										.arg(QString::number(mbTot, 'f', 1))
										.arg(pct)));
							} else {
								const auto mbRec = double(received) / (1024.0 * 1024.0);
								lbl->setText(Tr::Get(
									QString::fromUtf8("Загружено: %1 МБ...").arg(QString::number(mbRec, 'f', 1)),
									QString::fromUtf8("Downloaded: %1 MB...").arg(QString::number(mbRec, 'f', 1))));
							}
						}
					});

					connect(reply, &QNetworkReply::finished, this, [=]() {
						reply->deleteLater();
						if (session->file && session->file->isOpen()) {
							if (reply->bytesAvailable()) saveAvailable();
							if (!session->file->flush()) session->writeFailed = true;
							session->file->close();
						}

						const auto b = weakActionBtn ? weakActionBtn->data() : nullptr;
						const auto lbl = weakStatus.data();

						if (reply->error() != QNetworkReply::NoError) {
							if (reply->error() == QNetworkReply::OperationCanceledError) {
								QFile::remove(session->downloadPath);
								return;
							}
							QFile::remove(session->downloadPath);
							if (lbl) {
								lbl->setText(Tr::Get(
									QString::fromUtf8("Ошибка загрузки: %1").arg(reply->errorString()),
									QString::fromUtf8("Download error: %1").arg(reply->errorString())));
							}
							if (b) {
								b->setEnabled(true);
								b->setText(Tr::Value(u"Попробовать снова"_q, u"Try again"_q));
							}
							return;
						}

						const auto fi = QFileInfo(session->downloadPath);
						if (session->writeFailed || !fi.exists() || fi.size() != release.asset.size
							|| fi.size() <= 0 || release.asset.digest != "sha256:" + session->hash.result().toHex()) {
							QFile::remove(session->downloadPath);
							if (lbl) {
								lbl->setText(Tr::Get(
									u"Ошибка: загруженный файл повреждён или не полон."_q,
									u"Error: downloaded file is damaged or incomplete."_q));
							}
							if (b) {
								b->setEnabled(true);
								b->setText(Tr::Value(u"Попробовать снова"_q, u"Try again"_q));
							}
							return;
						}

#ifdef Q_OS_WIN
						QString newExePath;
						if (session->isZip) {
							if (lbl) {
								lbl->setText(Tr::Get(
									u"Распаковка обновления..."_q,
									u"Extracting update..."_q));
							}

							const auto extractDir = updateDir + u"extracted/"_q;
							QDir(extractDir).removeRecursively();
							QDir().mkpath(extractDir);

							const auto hasFiles = [&]() {
								return !QDir(extractDir).entryList(
									QDir::AllEntries | QDir::NoDotAndDotDot).isEmpty();
							};
							bool extracted = false;
							{
								QProcess tar;
								const auto sysTar = u"C:/Windows/System32/tar.exe"_q;
								const auto tarBin = QFile::exists(sysTar) ? sysTar : u"tar"_q;
								tar.start(tarBin, { u"-xf"_q, session->downloadPath, u"-C"_q, extractDir });
								if (tar.waitForFinished(60000)
									&& tar.exitStatus() == QProcess::NormalExit
									&& tar.exitCode() == 0
									&& hasFiles()) {
									extracted = true;
								}
							}
							if (!extracted) {
								QProcess ps;
								const auto psEscape = [](QString s) {
									return s.replace(u"'"_q, u"''"_q);
								};
								const auto nativeZip = psEscape(QDir::toNativeSeparators(session->downloadPath));
								const auto nativeDir = psEscape(QDir::toNativeSeparators(extractDir));
								ps.start(u"powershell"_q, {
									u"-NoProfile"_q,
									u"-NonInteractive"_q,
									u"-Command"_q,
									QString::fromUtf8("Expand-Archive -LiteralPath '%1' -DestinationPath '%2' -Force")
										.arg(nativeZip)
										.arg(nativeDir)
								});
								if (ps.waitForFinished(60000)
									&& ps.exitStatus() == QProcess::NormalExit
									&& ps.exitCode() == 0
									&& hasFiles()) {
									extracted = true;
								}
							}

							QFile::remove(session->downloadPath);

							if (!extracted) {
								if (lbl) {
									lbl->setText(Tr::Get(
										u"Ошибка распаковки архива обновления."_q,
										u"Failed to extract update archive."_q));
								}
								if (b) {
									b->setEnabled(true);
									b->setText(Tr::Value(u"Попробовать снова"_q, u"Try again"_q));
								}
								return;
							}

							// Search for current executable name, MakuGramR.exe, MakuGram.exe, or Telegram.exe
							QDirIterator it(extractDir, { u"*.exe"_q }, QDir::Files, QDirIterator::Subdirectories);
							while (it.hasNext()) {
								const auto found = it.next();
								const auto fn = QFileInfo(found).fileName();
								if (fn.contains(u"setup"_q, Qt::CaseInsensitive)
									|| fn.contains(u"installer"_q, Qt::CaseInsensitive)
									|| fn.contains(u"unins"_q, Qt::CaseInsensitive)) {
									continue;
								}
								if (fn.compare(cExeName(), Qt::CaseInsensitive) == 0) {
									newExePath = found;
									break;
								} else if (fn.compare(u"MakuGram.exe"_q, Qt::CaseInsensitive) == 0
									|| fn.compare(u"MakuGramR.exe"_q, Qt::CaseInsensitive) == 0
									|| fn.compare(u"Telegram.exe"_q, Qt::CaseInsensitive) == 0) {
									newExePath = found;
									break;
								}
							}

						} else {
							newExePath = session->downloadPath;
						}
						if (!IsWindowsClient(newExePath)) {
							if (lbl) {
								lbl->setText(Tr::Get(
									u"В обновлении нет исполняемого файла клиента Windows."_q,
									u"The update contains no Windows client executable."_q));
							}
							if (b) {
								b->setEnabled(true);
								b->setText(Tr::Value(u"Попробовать снова"_q, u"Try again"_q));
							}
							return;
						}
						session->extractedExePath = newExePath;
#endif
						session->readyToRestart = true;

						if (lbl) {
							lbl->setText(Tr::Get(
								u"Обновление загружено и готово к установке!\nНажмите кнопку ниже для перезапуска MakuGramR."_q,
								u"Update downloaded and ready to install!\nClick the button below to restart MakuGramR."_q));
						}
						if (b) {
							b->setEnabled(true);
							b->setText(Tr::Value(u"Перезапустить и обновить"_q, u"Restart and Update"_q));
						}
					});
				});

			*weakActionBtn = actionBtn;

			box->addButton(tr::lng_cancel(), [=] {
				if (session->reply) {
					session->reply->abort();
				}
				box->closeBox();
			});

			box->addLeftButton(Tr::Value(u"Открыть в GitHub"_q, u"Open on GitHub"_q), [=] {
				UrlClickHandler::Open(release.htmlUrl.isEmpty()
					? u"https://github.com/%1/releases/latest"_q.arg(kGitHubRepo)
					: release.htmlUrl);
			});

			box->lifetime().add([=] {
				if (session->reply) {
					session->reply->abort();
				}
			});
		}));
	}

	std::unique_ptr<QNetworkAccessManager> _network;
	bool _inProgress = false;
};

} // namespace

void CheckForUpdates(Window::SessionController *controller, bool silent) {
	if (!controller) {
		return;
	}
	UpdateManager::instance().check(base::make_weak(controller), silent);
}

} // namespace MakuGram
