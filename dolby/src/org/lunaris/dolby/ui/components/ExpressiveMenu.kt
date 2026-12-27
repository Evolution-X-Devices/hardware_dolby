/*
 * SPDX-FileCopyrightText: Evolution X
 * SPDX-License-Identifier: Apache-2.0
 */

package org.lunaris.dolby.ui.components

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.Check
import androidx.compose.material3.DropdownMenuGroup
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.DropdownMenuPopup
import androidx.compose.material3.ExperimentalMaterial3ExpressiveApi
import androidx.compose.material3.Icon
import androidx.compose.material3.LocalContentColor
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.MenuDefaults
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.unit.dp

/** Material 3 Expressive menu popup with a single, scrollable group. */
@OptIn(ExperimentalMaterial3ExpressiveApi::class)
@Composable
fun ExpressiveMenu(
    expanded: Boolean,
    onDismissRequest: () -> Unit,
    content: @Composable () -> Unit
) {
    val shape = MaterialTheme.shapes.large
    DropdownMenuPopup(expanded = expanded, onDismissRequest = onDismissRequest) {
        DropdownMenuGroup(
            shapes = MenuDefaults.groupShape(index = 0, count = 1).copy(
                shape = shape,
                inactiveShape = shape
            ),
            modifier = Modifier
                .heightIn(max = 400.dp)
                .verticalScroll(rememberScrollState())
        ) {
            content()
        }
    }
}

/** Entry [index] of [count] in an [ExpressiveMenu] that selects a value. */
@OptIn(ExperimentalMaterial3ExpressiveApi::class)
@Composable
fun ExpressiveMenuOption(
    text: String,
    selected: Boolean,
    index: Int,
    count: Int,
    onClick: () -> Unit,
    icon: ImageVector? = null
) {
    DropdownMenuItem(
        selected = selected,
        text = { MenuLabel(text, icon) },
        shapes = MenuDefaults.itemShape(index = index, count = count),
        trailingContent = if (selected) {
            {
                Icon(
                    imageVector = Icons.Rounded.Check,
                    contentDescription = null,
                    modifier = Modifier.size(MenuDefaults.TrailingIconSize)
                )
            }
        } else {
            null
        },
        onClick = onClick
    )
}

/** Entry [index] of [count] in an [ExpressiveMenu] that runs an action. */
@OptIn(ExperimentalMaterial3ExpressiveApi::class)
@Composable
fun ExpressiveMenuAction(
    text: String,
    icon: ImageVector,
    index: Int,
    count: Int,
    onClick: () -> Unit,
    color: Color = Color.Unspecified
) {
    DropdownMenuItem(
        text = { MenuLabel(text, icon, color) },
        shape = MenuDefaults.itemShape(index = index, count = count).shape,
        onClick = onClick
    )
}

@Composable
private fun MenuLabel(text: String, icon: ImageVector?, color: Color = Color.Unspecified) {
    Row(
        horizontalArrangement = Arrangement.spacedBy(12.dp),
        verticalAlignment = Alignment.CenterVertically
    ) {
        if (icon != null) {
            Icon(
                imageVector = icon,
                contentDescription = null,
                modifier = Modifier.size(20.dp),
                tint = if (color == Color.Unspecified) LocalContentColor.current else color
            )
        }
        Text(text = text, color = color)
    }
}
