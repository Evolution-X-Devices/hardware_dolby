/*
 * Copyright (C) 2024-2026 Lunaris AOSP
 * SPDX-License-Identifier: Apache-2.0
 */

package org.lunaris.dolby.data.autoeq

import android.content.Context
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import java.io.File

class AutoEqCache(context: Context) {
    private val baseDir = File(context.filesDir, "autoeq").apply { mkdirs() }
    private val profilesDir = File(baseDir, "profiles").apply { mkdirs() }

    private fun safeFileName(id: String): String =
        id.replace(Regex("[^a-zA-Z0-9._-]"), "_")

    private fun writeAtomic(target: File, content: String) {
        val temp = File(target.parentFile, "${target.name}.tmp")
        temp.writeText(content)
        if (!temp.renameTo(target)) {
            target.writeText(content)
            temp.delete()
        }
    }

    suspend fun saveMetadata(metadata: AutoEqMetadata) = withContext(Dispatchers.IO) {
        writeAtomic(File(baseDir, "metadata.json"), AutoEqMetadata.toJson(metadata))
    }

    suspend fun loadMetadata(): AutoEqMetadata? = withContext(Dispatchers.IO) {
        val file = File(baseDir, "metadata.json")
        if (!file.exists()) return@withContext null
        try {
            AutoEqMetadata.fromJson(file.readText())
        } catch (e: Exception) {
            file.delete()
            null
        }
    }

    suspend fun saveIndex(index: AutoEqIndex) = withContext(Dispatchers.IO) {
        writeAtomic(File(baseDir, "index.json"), AutoEqIndex.toJson(index))
    }

    suspend fun loadIndex(): AutoEqIndex? = withContext(Dispatchers.IO) {
        val file = File(baseDir, "index.json")
        if (!file.exists()) return@withContext null
        try {
            AutoEqIndex.fromJson(file.readText())
        } catch (e: Exception) {
            file.delete()
            null
        }
    }

    suspend fun saveProfile(profile: AutoEqProfile) = withContext(Dispatchers.IO) {
        writeAtomic(File(profilesDir, "${safeFileName(profile.id)}.json"), AutoEqProfile.toJson(profile))
    }

    suspend fun loadProfile(id: String): AutoEqProfile? = withContext(Dispatchers.IO) {
        val file = File(profilesDir, "${safeFileName(id)}.json")
        if (!file.exists()) return@withContext null
        try {
            AutoEqProfile.fromJson(file.readText())
        } catch (e: Exception) {
            file.delete()
            null
        }
    }
}
