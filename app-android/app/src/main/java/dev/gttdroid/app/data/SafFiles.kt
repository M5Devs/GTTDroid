/*
 * GTTDroid - app-android
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

package dev.gttdroid.app.data

import android.content.Context
import android.net.Uri
import android.provider.OpenableColumns
import androidx.documentfile.provider.DocumentFile
import java.io.File

/** SAF helpers; every copy streams through a 64 KiB buffer. */
object SafFiles {
    private const val BUFFER = 64 * 1024

    fun displayName(context: Context, uri: Uri): String {
        context.contentResolver.query(uri, null, null, null, null)?.use { cursor ->
            val index = cursor.getColumnIndex(OpenableColumns.DISPLAY_NAME)
            if (index >= 0 && cursor.moveToFirst()) {
                return cursor.getString(index) ?: "file"
            }
        }
        return uri.lastPathSegment ?: "file"
    }

    fun size(context: Context, uri: Uri): Long {
        context.contentResolver.query(uri, null, null, null, null)?.use { cursor ->
            val index = cursor.getColumnIndex(OpenableColumns.SIZE)
            if (index >= 0 && cursor.moveToFirst() && !cursor.isNull(index)) {
                return cursor.getLong(index)
            }
        }
        return -1L
    }

    fun copyUriToFile(context: Context, uri: Uri, destination: File): Long {
        destination.parentFile?.mkdirs()
        var total = 0L
        context.contentResolver.openInputStream(uri)?.use { input ->
            destination.outputStream().use { output ->
                val buffer = ByteArray(BUFFER)
                while (true) {
                    val read = input.read(buffer)
                    if (read <= 0) break
                    output.write(buffer, 0, read)
                    total += read
                }
            }
        } ?: return -1L
        return total
    }

    /** Copies every regular file below a SAF tree into [destination]. */
    fun copyTreeToDir(context: Context, treeUri: Uri, destination: File): List<File> {
        val root = DocumentFile.fromTreeUri(context, treeUri) ?: return emptyList()
        val copied = mutableListOf<File>()
        fun walk(document: DocumentFile, target: File) {
            for (child in document.listFiles()) {
                val name = child.name ?: continue
                if (name.startsWith(".")) continue
                if (child.isDirectory) {
                    val dir = File(target, name)
                    dir.mkdirs()
                    walk(child, dir)
                } else if (child.isFile) {
                    val file = File(target, name)
                    if (copyUriToFile(context, child.uri, file) >= 0) {
                        copied += file
                    }
                }
            }
        }
        destination.mkdirs()
        walk(root, destination)
        return copied
    }

    fun createFileInTree(
        context: Context,
        treeUri: Uri,
        name: String,
        mimeType: String,
    ): Uri? {
        val root = DocumentFile.fromTreeUri(context, treeUri) ?: return null
        val existing = root.findFile(name)
        existing?.delete()
        return root.createFile(mimeType, name)?.uri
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
    } catch (error: Throwable) {
        false
    }

    fun writeBytes(context: Context, uri: Uri, bytes: ByteArray): Boolean = try {
        context.contentResolver.openOutputStream(uri, "wt")?.use { it.write(bytes) }
        true
    } catch (error: Throwable) {
        false
    }
}
