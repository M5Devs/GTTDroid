/*
 * GTTDroid - gtt-radio-plugin
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef GTTRADIO_PATHS_H
#define GTTRADIO_PATHS_H

#include <string>

namespace gttradio {

/* Joins with a single '/' unless dir is empty or already ends with one. */
std::string JoinPath(const std::string& dir, const std::string& name);

/* Everything before the last separator ("" when there is none). */
std::string DirName(const std::string& path);

/* Everything after the last separator. */
std::string BaseName(const std::string& path);

/* Collapses "//" and drops a trailing slash (keeps a lone "/"). */
std::string NormalizeSlashes(const std::string& path);

bool IsAbsolutePath(const std::string& path);

}  // namespace gttradio

#endif /* GTTRADIO_PATHS_H */
