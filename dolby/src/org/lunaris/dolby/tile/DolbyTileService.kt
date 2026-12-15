/*
 * Copyright (C) 2024-2025 Lunaris AOSP
 * SPDX-License-Identifier: Apache-2.0
 */

package org.lunaris.dolby.tile

import android.content.res.Resources
import android.service.quicksettings.Tile
import android.service.quicksettings.TileService
import org.lunaris.dolby.R
import org.lunaris.dolby.data.DolbyRepository
import org.lunaris.dolby.service.DolbyEffectService

class DolbyTileService : TileService() {

    private var repository: DolbyRepository? = null

    private fun getRepository(): DolbyRepository {
        return repository ?: DolbyRepository(applicationContext).also { repository = it }
    }

    override fun onStartListening() {
        super.onStartListening()
        updateTile()
    }

    override fun onClick() {
        super.onClick()
        val repo = getRepository()
        val enabled = repo.getDolbyEnabled()
        repo.setDolbyEnabled(!enabled)
        if (!enabled) {
            DolbyEffectService.start(applicationContext)
        }
        updateTile()
    }

    override fun onDestroy() {
        repository?.close()
        repository = null
        super.onDestroy()
    }

    private fun updateTile() {
        qsTile?.apply {
            val repo = getRepository()
            val enabled = repo.getDolbyEnabled()
            state = if (enabled) Tile.STATE_ACTIVE else Tile.STATE_INACTIVE
            subtitle = getProfileName(repo)
            updateTile()
        }
    }

    private fun getProfileName(repo: DolbyRepository): String {
        val profile = repo.getCurrentProfile()
        val profiles = resources.getStringArray(R.array.dolby_profile_entries)
        val profileValues = resources.getStringArray(R.array.dolby_profile_values)
        
        return try {
            val index = profileValues.indexOf(profile.toString())
            if (index != -1) profiles[index] else getString(R.string.dolby_unknown)
        } catch (e: Exception) {
            getString(R.string.dolby_unknown)
        }
    }
}
