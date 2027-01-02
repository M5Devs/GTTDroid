/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

package com.m5dev.gttdroid.data

import android.content.Context
import android.content.Intent
import android.net.Uri
import android.os.ParcelFileDescriptor
import android.provider.DocumentsContract
import android.provider.OpenableColumns
import androidx.documentfile.provider.DocumentFile
import java.io.File

/** Result of copying a SAF tree into a local directory. */
data class TreeCopy(
    val files: List<File>,
    val skipped: Int,
    val error: String?,
) {
    val isEmpty: Boolean get() = files.isEmpty()
}

/** SAF helpers; every copy streams through a 64 KiB buffer. */
object SafFiles {
    private const val BUFFER = 64 * 1024
    private const val MAX_DEPTH = 8

    /**
     * Keeps read/write access across restarts. ColorOS and several document
     * providers throw instead of granting it; that is not fatal because the
     * copy happens in the current session either way.
     */
    fun takePersistable(context: Context, uri: Uri, write: Boolean = true) {
        var flags = Intent.FLAG_GRANT_READ_URI_PERMISSION
        if (write) {
            flags = flags or Intent.FLAG_GRANT_WRITE_URI_PERMISSION
        }
        try {
            context.contentResolver.takePersistableUriPermission(uri, flags)
        } catch (e: SecurityException) {
            ErrorCenter.log("SAF", "no persistable grant from ${describeUri(uri)}")
        } catch (e: IllegalArgumentException) {
            ErrorCenter.log("SAF", "URI without persistable grants from ${describeUri(uri)}")
        } catch (e: Throwable) {
            ErrorCenter.log("SAF", ErrorCenter.describe(e))
        }
    }

    fun displayName(context: Context, uri: Uri): String {
        try {
            context.contentResolver.query(uri, null, null, null, null)?.use { cursor ->
                val index = cursor.getColumnIndex(OpenableColumns.DISPLAY_NAME)
                if (index >= 0 && cursor.moveToFirst()) {
                    val name = cursor.getString(index)
                    if (!name.isNullOrBlank()) return name
                }
            }
        } catch (e: Throwable) {
            ErrorCenter.log("SAF", "displayName failed: ${ErrorCenter.describe(e)}")
        }
        return uri.lastPathSegment?.substringAfterLast('/') ?: "file"
    }

    fun size(context: Context, uri: Uri): Long {
        try {
            context.contentResolver.query(uri, null, null, null, null)?.use { cursor ->
                val index = cursor.getColumnIndex(OpenableColumns.SIZE)
                if (index >= 0 && cursor.moveToFirst() && !cursor.isNull(index)) {
                    return cursor.getLong(index)
                }
            }
        } catch (e: Throwable) {
            ErrorCenter.log("SAF", "size failed: ${ErrorCenter.describe(e)}")
        }
        return -1L
    }

    fun copyUriToFile(context: Context, uri: Uri, destination: File): Long {
        return try {
            destination.parentFile?.mkdirs()
            var total = 0L
            val input = context.contentResolver.openInputStream(uri) ?: return -1L
            input.use { source ->
                destination.outputStream().use { output ->
                    val buffer = ByteArray(BUFFER)
                    while (true) {
                        val read = source.read(buffer)
                        if (read <= 0) break
                        output.write(buffer, 0, read)
                        total += read
                    }
                }
            }
            total
        } catch (e: Throwable) {
            ErrorCenter.log("SAF", "copy failed for ${describeUri(uri)}: ${ErrorCenter.describe(e)}")
            -1L
        }
    }

    /**
     * Copies every regular file below a SAF tree into [destination]. A broken
     * provider can fail at any level (ColorOS does), so every step is guarded
     * and the caller gets a readable reason instead of an exception.
     */
    fun copyTree(context: Context, treeUri: Uri, destination: File): TreeCopy {
        if (!isUsableTree(treeUri)) {
            return TreeCopy(
                emptyList(),
                0,
                "The picker returned ${describeUri(treeUri)}, which is not a folder. " +
                    "Type the folder path instead.",
            )
        }
        val root = try {
            DocumentFile.fromTreeUri(context, treeUri)
        } catch (e: Throwable) {
            ErrorCenter.report("Folder access", e)
            null
        }
        if (root == null) {
            return TreeCopy(emptyList(), 0, "The selected folder cannot be opened")
        }
        takePersistable(context, treeUri, write = false)

        val copied = mutableListOf<File>()
        var skipped = 0
        destination.mkdirs()

        fun walk(document: DocumentFile, target: File, depth: Int) {
            if (depth > MAX_DEPTH) {
                skipped++
                return
            }
            val children = try {
                document.listFiles()
            } catch (e: Throwable) {
                ErrorCenter.log("SAF", "listFiles failed: ${ErrorCenter.describe(e)}")
                skipped++
                return
            }
            for (child in children) {
                val rawName = try {
                    child.name
                } catch (e: Throwable) {
                    null
                } ?: continue
                if (rawName.startsWith(".")) continue
                val name = sanitize(rawName)
                val isDirectory = try {
                    child.isDirectory
                } catch (e: Throwable) {
                    false
                }
                if (isDirectory) {
                    val dir = File(target, name)
                    dir.mkdirs()
                    walk(child, dir, depth + 1)
                } else {
                    val file = File(target, name)
                    if (copyUriToFile(context, child.uri, file) >= 0) {
                        copied += file
                    } else {
                        skipped++
                    }
                }
            }
        }

        try {
            walk(root, destination, 0)
        } catch (e: Throwable) {
            ErrorCenter.report("Folder copy", e)
            return TreeCopy(copied, skipped, "Copying stopped: ${ErrorCenter.describe(e)}")
        }
        val error = when {
            copied.isEmpty() -> "No readable audio files in the selected folder"
            skipped > 0 -> "$skipped files could not be read"
            else -> null
        }
        return TreeCopy(copied, skipped, error)
    }

    fun createFileInTree(
        context: Context,
        treeUri: Uri,
        name: String,
        mimeType: String,
    ): Uri? {
        return try {
            val root = DocumentFile.fromTreeUri(context, treeUri) ?: return null
            takePersistable(context, treeUri, write = true)
            root.findFile(name)?.delete()
            root.createFile(mimeType, name)?.uri
        } catch (e: Throwable) {
            ErrorCenter.report("Folder write", e)
            null
        }
    }

    fun copyFileToUri(context: Context, source: File, uri: Uri): Boolean = try {
        context.contentResolver.openOutputStream(uri, "wt")?.use { output ->
            source.inputStream().use { input ->
                val buffer = ByteArray(BUFFER)
                while (true) {
                    val read = input.read(buffer)
                    if (read <= 0) break
                    output.write(buffer, 0, read)
                }
            }
        }
        true
    } catch (e: Throwable) {
        ErrorCenter.log("SAF", "write failed: ${ErrorCenter.describe(e)}")
        false
    }

    fun writeBytes(context: Context, uri: Uri, bytes: ByteArray): Boolean = try {
        context.contentResolver.openOutputStream(uri, "wt")?.use { it.write(bytes) }
        true
    } catch (e: Throwable) {
        ErrorCenter.log("SAF", "writeBytes failed: ${ErrorCenter.describe(e)}")
        false
    }

    /**
     * Writes [source] to `<tree>/<relativePath>`, creating the directories in
     * between. Used to install `<code>.osw` under
     * `audio/STREAMS/` on Android 11+, where the game directory is not
     * reachable through a plain path.
     */
    fun writeFileUnder(
        context: Context,
        treeUri: Uri,
        relativePath: String,
        source: File,
        mimeType: String = "application/octet-stream",
    ): Boolean {
        return try {
            val parts = relativePath.split('/').filter { it.isNotBlank() }
            if (parts.isEmpty()) return false
            val root = DocumentFile.fromTreeUri(context, treeUri) ?: return false
            takePersistable(context, treeUri, write = true)
            var dir = root
            for (segment in parts.dropLast(1)) {
                val next = dir.findFile(segment) ?: dir.createDirectory(segment)
                dir = next ?: return false
            }
            val name = parts.last()
            dir.findFile(name)?.delete()
            val target = dir.createFile(mimeType, name) ?: return false
            copyFileToUri(context, source, target.uri)
        } catch (e: Throwable) {
            ErrorCenter.report("Folder write", e)
            false
        }
    }

    /**
     * Creates (or replaces) `<tree>/<relativePath>` and returns its URI, so
     * the caller can stream straight into a file descriptor instead of
     * staging a copy in the app cache.
     */
    fun createFileUnder(
        context: Context,
        treeUri: Uri,
        relativePath: String,
        mimeType: String = "application/octet-stream",
    ): Uri? {
        return try {
            val parts = relativePath.split('/').filter { it.isNotBlank() }
            if (parts.isEmpty()) return null
            val root = DocumentFile.fromTreeUri(context, treeUri) ?: return null
            takePersistable(context, treeUri, write = true)
            var dir = root
            for (segment in parts.dropLast(1)) {
                dir = dir.findFile(segment) ?: dir.createDirectory(segment) ?: return null
            }
            val name = parts.last()
            dir.findFile(name)?.delete()
            dir.createFile(mimeType, name)?.uri
        } catch (e: Throwable) {
            ErrorCenter.report("Folder write", e)
            null
        }
    }

    fun openDescriptor(context: Context, uri: Uri, mode: String): ParcelFileDescriptor? =
        try {
            context.contentResolver.openFileDescriptor(uri, mode)
        } catch (e: Throwable) {
            ErrorCenter.log("SAF", "openDescriptor failed: ${ErrorCenter.describe(e)}")
            null
        }

    /** Renames a document in place; used to move a finished `.tmp` into place. */
    fun renameDocument(context: Context, uri: Uri, displayName: String): Boolean =
        try {
            DocumentsContract.renameDocument(context.contentResolver, uri, displayName) != null
        } catch (e: Throwable) {
            ErrorCenter.log("SAF", "rename failed: ${ErrorCenter.describe(e)}")
            false
        }

    /** Deletes the documents under `<tree>/<relativeDir>` ending in a suffix. */
    fun deleteTempUnder(
        context: Context,
        treeUri: Uri,
        relativeDir: String,
        suffixes: List<String>,
    ): Int {
        var deleted = 0
        try {
            var dir: DocumentFile? = DocumentFile.fromTreeUri(context, treeUri)
            for (segment in relativeDir.split('/').filter { it.isNotBlank() }) {
                dir = dir?.findFile(segment) ?: return 0
            }
            for (child in dir?.listFiles().orEmpty()) {
                val name = try {
                    child.name
                } catch (e: Throwable) {
                    null
                } ?: continue
                if (suffixes.any { name.endsWith(it) } && child.delete()) {
                    deleted++
                }
            }
        } catch (e: Throwable) {
            ErrorCenter.log("SAF", "temp cleanup failed: ${ErrorCenter.describe(e)}")
        }
        return deleted
    }

    /** Copies `<tree>/<relativePath>` into [destination]; false when absent. */
    fun copyUnderToFile(
        context: Context,
        treeUri: Uri,
        relativePath: String,
        destination: File,
    ): Boolean {
        return try {
            var dir: DocumentFile? = DocumentFile.fromTreeUri(context, treeUri)
            val parts = relativePath.split('/').filter { it.isNotBlank() }
            if (parts.isEmpty()) return false
            for (segment in parts.dropLast(1)) {
                dir = dir?.findFile(segment) ?: return false
            }
            val file = dir?.findFile(parts.last()) ?: return false
            if (!file.isFile) return false
            destination.parentFile?.mkdirs()
            destination.outputStream().use { output ->
                context.contentResolver.openInputStream(file.uri)?.use { input ->
                    input.copyTo(output, BUFFER)
                } ?: return false
            }
            true
        } catch (e: Throwable) {
            ErrorCenter.log("SAF", "read failed: ${ErrorCenter.describe(e)}")
            false
        }
    }

    /** URI of `<tree>/<relativePath>`, or null when it is not there. */
    fun findUnder(context: Context, treeUri: Uri, relativePath: String): Uri? {
        return try {
            var dir: DocumentFile? = DocumentFile.fromTreeUri(context, treeUri)
            val parts = relativePath.split('/').filter { it.isNotBlank() }
            if (parts.isEmpty()) return null
            for (segment in parts.dropLast(1)) {
                dir = dir?.findFile(segment) ?: return null
            }
            dir?.findFile(parts.last())?.takeIf { it.isFile }?.uri
        } catch (e: Throwable) {
            ErrorCenter.log("SAF", "find failed: ${ErrorCenter.describe(e)}")
            null
        }
    }

    fun existsUnder(context: Context, treeUri: Uri, relativePath: String): Boolean {
        return try {
            var dir: DocumentFile? = DocumentFile.fromTreeUri(context, treeUri)
            val parts = relativePath.split('/').filter { it.isNotBlank() }
            if (parts.isEmpty()) return false
            for (segment in parts.dropLast(1)) {
                dir = dir?.findFile(segment) ?: return false
            }
            dir?.findFile(parts.last())?.isFile == true
        } catch (e: Throwable) {
            false
        }
    }

    fun deleteUnder(context: Context, treeUri: Uri, relativePath: String): Boolean {
        return try {
            var dir: DocumentFile? = DocumentFile.fromTreeUri(context, treeUri)
            val parts = relativePath.split('/').filter { it.isNotBlank() }
            if (parts.isEmpty()) return false
            for (segment in parts.dropLast(1)) {
                dir = dir?.findFile(segment) ?: return false
            }
            val file = dir?.findFile(parts.last()) ?: return true
            file.delete()
        } catch (e: Throwable) {
            ErrorCenter.log("SAF", "delete failed: ${ErrorCenter.describe(e)}")
            false
        }
    }

    private fun sanitize(name: String): String =
        name.replace('/', '_').replace('\u0000', '_').trim().ifBlank { "file" }
}
