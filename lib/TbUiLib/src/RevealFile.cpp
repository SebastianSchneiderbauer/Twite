/*
 Copyright (C) 2026 Sebastian Schneiderbauer

 This file is part of Twite, a fork of TrenchBroom.

 Twite is free software: you can redistribute it and/or modify
 it under the terms of the GNU General Public License as published by
 the Free Software Foundation, either version 3 of the License, or
 (at your option) any later version.

 Twite is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 GNU General Public License for more details.

 You should have received a copy of the GNU General Public License
 along with Twite. If not, see <http://www.gnu.org/licenses/>.
 */

#include "ui/RevealFile.h"

#include <QDesktopServices>
#include <QObject>
#include <QProcess>
#include <QUrl>

#include "ui/QPathUtils.h"

namespace tb::ui
{

QString revealFileLabel()
{
#if defined(Q_OS_MACOS)
  return QObject::tr("Reveal in Finder");
#elif defined(Q_OS_WIN)
  return QObject::tr("Show in Explorer");
#else
  return QObject::tr("Show in File Manager");
#endif
}

void revealFile(const std::filesystem::path& path)
{
#if defined(Q_OS_MACOS)
  QProcess::startDetached("/usr/bin/open", {"-R", pathAsQString(path)});
#elif defined(Q_OS_WIN)
  QProcess::startDetached("explorer.exe", {"/select,", pathAsQString(path)});
#else
  QDesktopServices::openUrl(QUrl::fromLocalFile(pathAsQString(path.parent_path())));
#endif
}

} // namespace tb::ui
