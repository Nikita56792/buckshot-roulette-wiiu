#!/usr/bin/env python3
"""Reapply local two-viewport adaptation after translating the network scripts."""
import os
import re
from pathlib import Path

def apply(directory: Path):
    for stem, method, call in (
        ('m_p__interaction_manager', 'MP_InteractionManager::CheckPickupLerp',
         'mp_runtime::updateLocalHoverDescription(*this);'),
        ('m_p__pickup_indicator', 'MP_PickupIndicator::CheckIfActive',
         'if(mp_runtime::updateSharedPickupHover(*this)) return;'),
        ('m_p__description_manager', 'MP_DescriptionManager::CheckInteraction',
         'if(mp_runtime::checkLocalDescription(*this)) return;'),
    ):
        path = directory / (stem + '.cpp')
        text = path.read_text()
        include = '#include "scene/mp_local_hover.h"'
        if include not in text:
            text = include + '\n' + text
        start = text.index('void ' + method + '() {')
        if stem == 'm_p__interaction_manager':
            end = text.index('\nvoid ', start + 1)
            body = text[start:end]
            if 'activeParent = parent;' not in body:
                body = re.sub(r'(\bintermediary->intermed_activeParent\s*=\s*(parent|nullptr);)',
                              lambda m: 'activeParent = ' + m[2] + '; ' + m[1], body)
            if call not in body:
                offset = body.rindex('}')
                body = body[:offset] + '\t' + call + '\n' + body[offset:]
            text = text[:start] + body + text[end:]
            # Reapply the already ported per-player interaction branch selection.
            begin = text.index('void MP_InteractionManager::CheckInteractionBranch() {')
            end = text.find('\nvoid ', begin + 1)
            if end < 0:
                end = len(text)
            text = text[:begin] + text[begin:end].replace('intermediary->intermed_activeParent', 'activeParent') + text[end:]
        else:
            signature = 'void ' + method + '() {'
            if call not in text:
                text = text.replace(signature, signature + '\n\t' + call)
        if stem == 'm_p__pickup_indicator' and 'if(!GlobalSteam.local_dual_screen) { // local description ownership' not in text:
            first = text.index('\t// description.uiArray[0].text')
            last = text.index('\n\n}', first)
            # Only the two label assignments and BeginLerp belong to a client.
            # Keep source sound, lift timing and shared movement unchanged.
            block = text[first:last]
            assignments, movement = block.split('\telapsed = 0;', 1)
            movement, begin = movement.split('\t// description.BeginLerp()', 1)
            text = (text[:first] + '\tif(!GlobalSteam.local_dual_screen) { // local description ownership\n'
                    + assignments + '\t}\n\telapsed = 0;' + movement
                    + '\tif(!GlobalSteam.local_dual_screen) {\n\t// description.BeginLerp()' + begin
                    + '\n\t}' + text[last:])
        path.write_text(text)

if __name__ == '__main__':
    apply(Path(os.environ.get('OPENBR_GENERATED_DIR', 'ports/wiiu/src/generated')))
