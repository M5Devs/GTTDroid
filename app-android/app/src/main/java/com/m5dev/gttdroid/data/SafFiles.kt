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

    private fun sanitize(name: String): String =
        name.replace('/', '_').replace('\u0000', '_').trim().ifBlank { "file" }
}
