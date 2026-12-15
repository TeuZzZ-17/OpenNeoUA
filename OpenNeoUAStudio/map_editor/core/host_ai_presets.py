"""Host AI presets for the Map Editor; only existing LDF fields are used."""

HOST_AI_PRESETS = {
    'Passive': {'label': 'Passive', 'description': 'Slow expansion and cautious defense. No dedicated Host attacks.', 'con_budget': 25, 'con_delay': 45000, 'def_budget': 45, 'def_delay': 20000, 'rec_budget': 20, 'rec_delay': 50000, 'rob_budget': 0, 'rob_delay': 0, 'pow_budget': 25, 'pow_delay': 30000, 'rad_budget': 5, 'rad_delay': 45000, 'saf_budget': 55, 'saf_delay': 15000, 'cpl_budget': 10, 'cpl_delay': 60000},
    'Defensive': {'label': 'Defensive', 'description': 'Prioritizes defense and safety while expanding carefully.', 'con_budget': 55, 'con_delay': 20000, 'def_budget': 85, 'def_delay': 8000, 'rec_budget': 45, 'rec_delay': 25000, 'rob_budget': 35, 'rob_delay': 35000, 'pow_budget': 45, 'pow_delay': 12000, 'rad_budget': 20, 'rad_delay': 22000, 'saf_budget': 80, 'saf_delay': 6000, 'cpl_budget': 20, 'cpl_delay': 35000},
    'Super Defensive': {'label': 'Strong Defense', 'description': 'Maximum defensive posture with very strong fortification.', 'con_budget': 70, 'con_delay': 12000, 'def_budget': 100, 'def_delay': 0, 'rec_budget': 50, 'rec_delay': 18000, 'rob_budget': 30, 'rob_delay': 40000, 'pow_budget': 55, 'pow_delay': 8000, 'rad_budget': 35, 'rad_delay': 12000, 'saf_budget': 100, 'saf_delay': 0, 'cpl_budget': 20, 'cpl_delay': 45000},
    'Balanced': {'label': 'Balanced', 'description': 'Balanced conquest, defense, recon and attacks.', 'con_budget': 70, 'con_delay': 0, 'def_budget': 70, 'def_delay': 0, 'rec_budget': 70, 'rec_delay': 0, 'rob_budget': 70, 'rob_delay': 0, 'pow_budget': 40, 'pow_delay': 0, 'rad_budget': 10, 'rad_delay': 0, 'saf_budget': 40, 'saf_delay': 0, 'cpl_budget': 20, 'cpl_delay': 0},
    'Expansionist': {'label': 'Expansionist', 'description': 'Expands quickly and fights for map control early.', 'con_budget': 90, 'con_delay': 0, 'def_budget': 55, 'def_delay': 12000, 'rec_budget': 75, 'rec_delay': 0, 'rob_budget': 55, 'rob_delay': 92160, 'pow_budget': 65, 'pow_delay': 0, 'rad_budget': 30, 'rad_delay': 10000, 'saf_budget': 35, 'saf_delay': 20000, 'cpl_budget': 50, 'cpl_delay': 6000},
    'Aggressive': {'label': 'Aggressive', 'description': 'Attack-focused behavior with steady conquest pressure.', 'con_budget': 75, 'con_delay': 15360, 'def_budget': 55, 'def_delay': 16000, 'rec_budget': 80, 'rec_delay': 0, 'rob_budget': 95, 'rob_delay': 0, 'pow_budget': 55, 'pow_delay': 0, 'rad_budget': 20, 'rad_delay': 15000, 'saf_budget': 25, 'saf_delay': 30000, 'cpl_budget': 45, 'cpl_delay': 6000},
    'Super Aggressive': {'label': 'All-Out Attack', 'description': 'Fast attacks and high pressure with limited caution.', 'con_budget': 85, 'con_delay': 20480, 'def_budget': 45, 'def_delay': 25000, 'rec_budget': 95, 'rec_delay': 5120, 'rob_budget': 100, 'rob_delay': 0, 'pow_budget': 65, 'pow_delay': 0, 'rad_budget': 25, 'rad_delay': 8000, 'saf_budget': 20, 'saf_delay': 45000, 'cpl_budget': 60, 'cpl_delay': 0},
    'Fortress': {'label': 'Fortress', 'description': 'Builds a fortified base and holds territory strongly.', 'con_budget': 55, 'con_delay': 18000, 'def_budget': 100, 'def_delay': 0, 'rec_budget': 35, 'rec_delay': 30000, 'rob_budget': 40, 'rob_delay': 184320, 'pow_budget': 70, 'pow_delay': 5000, 'rad_budget': 55, 'rad_delay': 8000, 'saf_budget': 100, 'saf_delay': 0, 'cpl_budget': 0, 'cpl_delay': 0},
    'Builder': {'label': 'Builder', 'description': 'Prioritizes construction, power and infrastructure growth.', 'con_budget': 75, 'con_delay': 15360, 'def_budget': 60, 'def_delay': 12000, 'rec_budget': 60, 'rec_delay': 8000, 'rob_budget': 55, 'rob_delay': 122880, 'pow_budget': 95, 'pow_delay': 0, 'rad_budget': 65, 'rad_delay': 12000, 'saf_budget': 65, 'saf_delay': 18000, 'cpl_budget': 35, 'cpl_delay': 12000},
    'Raider': {'label': 'Raider', 'description': 'Fast scouting and attacks with light defensive commitment.', 'con_budget': 55, 'con_delay': 12000, 'def_budget': 35, 'def_delay': 35000, 'rec_budget': 90, 'rec_delay': 0, 'rob_budget': 100, 'rob_delay': 10240, 'pow_budget': 40, 'pow_delay': 8000, 'rad_budget': 15, 'rad_delay': 20000, 'saf_budget': 20, 'saf_delay': 40000, 'cpl_budget': 55, 'cpl_delay': 0},
    'Recon Heavy': {'label': 'Scout', 'description': 'Strong recon and radar awareness before committing attacks.', 'con_budget': 60, 'con_delay': 30720, 'def_budget': 50, 'def_delay': 22000, 'rec_budget': 100, 'rec_delay': 0, 'rob_budget': 65, 'rob_delay': 92160, 'pow_budget': 45, 'pow_delay': 10000, 'rad_budget': 90, 'rad_delay': 0, 'saf_budget': 30, 'saf_delay': 30000, 'cpl_budget': 35, 'cpl_delay': 16000},
    'No Builder': {'label': 'Mobile Assault', 'description': 'No power, radar or flak construction. Scouts and attacks enemy Hosts.', 'con_budget': 0, 'con_delay': 0, 'def_budget': 55, 'def_delay': 12000, 'rec_budget': 75, 'rec_delay': 0, 'rob_budget': 85, 'rob_delay': 0, 'pow_budget': 0, 'pow_delay': 0, 'rad_budget': 0, 'rad_delay': 0, 'saf_budget': 0, 'saf_delay': 0, 'cpl_budget': 45, 'cpl_delay': 5000},
    'Mobile Hunter': {'label': 'Mobile Hunter', 'description': 'Mobile host behavior with aggressive target hunting.', 'con_budget': 50, 'con_delay': 18000, 'def_budget': 45, 'def_delay': 25000, 'rec_budget': 85, 'rec_delay': 0, 'rob_budget': 95, 'rob_delay': 15360, 'pow_budget': 50, 'pow_delay': 6000, 'rad_budget': 35, 'rad_delay': 8000, 'saf_budget': 20, 'saf_delay': 40000, 'cpl_budget': 88, 'cpl_delay': 0},
    'Boss AI': {'label': 'Boss', 'description': 'Maximum budgets across all AI systems.', 'con_budget': 100, 'con_delay': 0, 'def_budget': 100, 'def_delay': 0, 'rec_budget': 100, 'rec_delay': 0, 'rob_budget': 100, 'rob_delay': 0, 'pow_budget': 100, 'pow_delay': 0, 'rad_budget': 100, 'rad_delay': 0, 'saf_budget': 100, 'saf_delay': 0, 'cpl_budget': 100, 'cpl_delay': 0},
    'Sleeping Giant': {'label': 'Sleeping Giant', 'description': 'Starts slowly, then becomes dangerous later.', 'con_budget': 35, 'con_delay': 180000, 'def_budget': 85, 'def_delay': 0, 'rec_budget': 30, 'rec_delay': 120000, 'rob_budget': 90, 'rob_delay': 300000, 'pow_budget': 70, 'pow_delay': 0, 'rad_budget': 20, 'rad_delay': 120000, 'saf_budget': 70, 'saf_delay': 0, 'cpl_budget': 20, 'cpl_delay': 600000},
    'Sector Leech': {'label': 'Fast Expansion', 'description': 'Captures sectors aggressively while building very little.', 'con_budget': 99, 'con_delay': 0, 'def_budget': 45, 'def_delay': 0, 'rec_budget': 75, 'rec_delay': 0, 'rob_budget': 35, 'rob_delay': 120000, 'pow_budget': 15, 'pow_delay': 0, 'rad_budget': 5, 'rad_delay': 0, 'saf_budget': 10, 'saf_delay': 0, 'cpl_budget': 0, 'cpl_delay': 0},
    'Fortress Rat': {'label': 'Fortress Defense', 'description': 'Defensive holdout that fortifies instead of roaming.', 'con_budget': 25, 'con_delay': 60000, 'def_budget': 99, 'def_delay': 0, 'rec_budget': 20, 'rec_delay': 0, 'rob_budget': 35, 'rob_delay': 180000, 'pow_budget': 75, 'pow_delay': 0, 'rad_budget': 20, 'rad_delay': 60000, 'saf_budget': 95, 'saf_delay': 0, 'cpl_budget': 0, 'cpl_delay': 0},
    'Robo Hunter': {'label': 'Host Hunter', 'description': 'Focuses attacks on enemy host stations.', 'con_budget': 55, 'con_delay': 0, 'def_budget': 45, 'def_delay': 0, 'rec_budget': 65, 'rec_delay': 0, 'rob_budget': 97, 'rob_delay': 60000, 'pow_budget': 35, 'pow_delay': 0, 'rad_budget': 15, 'rad_delay': 0, 'saf_budget': 25, 'saf_delay': 0, 'cpl_budget': 20, 'cpl_delay': 240000},
    'Scout Swarm': {'label': 'Scout Swarm', 'description': 'Recon-heavy pressure with many light probes.', 'con_budget': 70, 'con_delay': 20480, 'def_budget': 35, 'def_delay': 0, 'rec_budget': 99, 'rec_delay': 0, 'rob_budget': 45, 'rob_delay': 120000, 'pow_budget': 25, 'pow_delay': 0, 'rad_budget': 60, 'rad_delay': 0, 'saf_budget': 10, 'saf_delay': 0, 'cpl_budget': 15, 'cpl_delay': 300000},
    'Aggressive Expansion': {'label': 'Aggressive Expansion', 'description': 'Starts fast with high pressure and chaotic expansion.', 'con_budget': 95, 'con_delay': 0, 'def_budget': 90, 'def_delay': 0, 'rec_budget': 90, 'rec_delay': 0, 'rob_budget': 90, 'rob_delay': 30000, 'pow_budget': 60, 'pow_delay': 0, 'rad_budget': 30, 'rad_delay': 0, 'saf_budget': 60, 'saf_delay': 30000, 'cpl_budget': 35, 'cpl_delay': 120000},
    'Dead City Governor': {'label': 'Radar Defense', 'description': 'Defensive radar control with little direct aggression.', 'con_budget': 35, 'con_delay': 60000, 'def_budget': 95, 'def_delay': 0, 'rec_budget': 70, 'rec_delay': 0, 'rob_budget': 25, 'rob_delay': 300000, 'pow_budget': 50, 'pow_delay': 0, 'rad_budget': 80, 'rad_delay': 0, 'saf_budget': 75, 'saf_delay': 0, 'cpl_budget': 0, 'cpl_delay': 0},
    'Glass Cannon': {'label': 'Fragile Attacker', 'description': 'Strong attacks with weak defense and safety.', 'con_budget': 65, 'con_delay': 30720, 'def_budget': 20, 'def_delay': 0, 'rec_budget': 70, 'rec_delay': 10240, 'rob_budget': 99, 'rob_delay': 0, 'pow_budget': 20, 'pow_delay': 0, 'rad_budget': 10, 'rad_delay': 0, 'saf_budget': 5, 'saf_delay': 0, 'cpl_budget': 10, 'cpl_delay': 0},
    'Cold War Turtle': {'label': 'Slow Buildup', 'description': 'Delayed industrial buildup into heavy defense.', 'con_budget': 40, 'con_delay': 300000, 'def_budget': 90, 'def_delay': 120000, 'rec_budget': 40, 'rec_delay': 180000, 'rob_budget': 50, 'rob_delay': 420000, 'pow_budget': 85, 'pow_delay': 0, 'rad_budget': 40, 'rad_delay': 180000, 'saf_budget': 90, 'saf_delay': 60000, 'cpl_budget': 5, 'cpl_delay': 900000},
    'Mobile Bastard': {'label': 'Nomadic Host', 'description': 'Very mobile host behavior with frequent relocation.', 'con_budget': 60, 'con_delay': 0, 'def_budget': 60, 'def_delay': 0, 'rec_budget': 70, 'rec_delay': 0, 'rob_budget': 65, 'rob_delay': 90000, 'pow_budget': 40, 'pow_delay': 0, 'rad_budget': 20, 'rad_delay': 0, 'saf_budget': 35, 'saf_delay': 0, 'cpl_budget': 95, 'cpl_delay': 60000},
    'Border Guard': {'label': 'Border Guard', 'description': 'Holds a fixed position with defense squads and flak. No conquest or Host attacks.', 'con_budget': 0, 'con_delay': 0, 'def_budget': 95, 'def_delay': 0, 'rec_budget': 25, 'rec_delay': 92160, 'rob_budget': 0, 'rob_delay': 0, 'pow_budget': 65, 'pow_delay': 15360, 'rad_budget': 55, 'rad_delay': 46080, 'saf_budget': 90, 'saf_delay': 0, 'cpl_budget': 0, 'cpl_delay': 0},
    'Grid Engineer': {'label': 'Power Builder', 'description': 'Builds power first, then radar. Expands after one minute and avoids Host attacks.', 'con_budget': 65, 'con_delay': 61440, 'def_budget': 65, 'def_delay': 0, 'rec_budget': 50, 'rec_delay': 30720, 'rob_budget': 0, 'rob_delay': 0, 'pow_budget': 98, 'pow_delay': 0, 'rad_budget': 85, 'rad_delay': 20480, 'saf_budget': 40, 'saf_delay': 92160, 'cpl_budget': 0, 'cpl_delay': 0},
    'Nomad': {'label': 'Nomad', 'description': 'Relocates and captures sectors without building. No dedicated Host attacks.', 'con_budget': 90, 'con_delay': 10240, 'def_budget': 55, 'def_delay': 20480, 'rec_budget': 80, 'rec_delay': 0, 'rob_budget': 0, 'rob_delay': 0, 'pow_budget': 0, 'pow_delay': 0, 'rad_budget': 0, 'rad_delay': 0, 'saf_budget': 0, 'saf_delay': 0, 'cpl_budget': 98, 'cpl_delay': 0},
    'Siege Reserve': {'label': 'Delayed Siege', 'description': 'Fortifies and scouts before launching frequent Host attacks after five minutes.', 'con_budget': 45, 'con_delay': 122880, 'def_budget': 85, 'def_delay': 0, 'rec_budget': 75, 'rec_delay': 30720, 'rob_budget': 98, 'rob_delay': 307200, 'pow_budget': 85, 'pow_delay': 0, 'rad_budget': 65, 'rad_delay': 61440, 'saf_budget': 85, 'saf_delay': 15360, 'cpl_budget': 0, 'cpl_delay': 0},
    'Silent Watch': {'label': 'Observer', 'description': 'Uses radar and scouts only. No expansion, defense squads or Host attacks.', 'con_budget': 0, 'con_delay': 0, 'def_budget': 0, 'def_delay': 0, 'rec_budget': 95, 'rec_delay': 0, 'rob_budget': 0, 'rob_delay': 0, 'pow_budget': 0, 'pow_delay': 0, 'rad_budget': 95, 'rad_delay': 0, 'saf_budget': 0, 'saf_delay': 0, 'cpl_budget': 0, 'cpl_delay': 0},
    'Dormant': {'label': 'Dormant', 'description': 'Disables all eight strategic tasks. Existing units and turrets can still fight.', 'con_budget': 0, 'con_delay': 0, 'def_budget': 0, 'def_delay': 0, 'rec_budget': 0, 'rec_delay': 0, 'rob_budget': 0, 'rob_delay': 0, 'pow_budget': 0, 'pow_delay': 0, 'rad_budget': 0, 'rad_delay': 0, 'saf_budget': 0, 'saf_delay': 0, 'cpl_budget': 0, 'cpl_delay': 0},
}

CUSTOM_AI_PRESETS = {}


def preset_label(name):
    return HOST_AI_PRESETS.get(name, {}).get('label', name)


def _preset_values(name, values):
    from .ldf_model import HOST_AI_FIELDS, HOST_AI_BUDGET_FIELDS
    if not isinstance(name, str) or not name.strip() or '\n' in name or '\r' in name:
        raise ValueError('The preset needs a single-line name.')
    if name in HOST_AI_PRESETS or name == 'Custom':
        raise ValueError('Choose a new name for your custom preset.')
    if not isinstance(values, dict) or any(key not in values for key in HOST_AI_FIELDS):
        raise ValueError('The preset must contain all host AI budgets and delays.')
    result = {'preset': name}
    for key in HOST_AI_FIELDS:
        value = values[key]
        limit = 100 if key in HOST_AI_BUDGET_FIELDS else 2147483647
        if type(value) is not int or not 0 <= value <= limit:
            raise ValueError(f'Invalid value for {key}; expected an integer from 0 to {limit}.')
        result[key] = value
    return result


def save_ai_preset(path, name, values):
    import json
    from .ldf_model import atomic_write_bytes
    result = _preset_values(name, values)
    payload = {'version': 1, 'name': name,
               'values': {key: value for key, value in result.items() if key != 'preset'}}
    atomic_write_bytes(str(path), json.dumps(payload, ensure_ascii=False, indent=2).encode('utf-8'))
    CUSTOM_AI_PRESETS[name] = result
    return result


def load_ai_preset(path):
    import json
    from pathlib import Path
    payload = json.loads(Path(path).read_text(encoding='utf-8-sig'))
    if not isinstance(payload, dict) or payload.get('version') != 1:
        raise ValueError('Unsupported Host AI preset file.')
    result = _preset_values(payload.get('name'), payload.get('values'))
    CUSTOM_AI_PRESETS[result['preset']] = result
    return result


def host_ai_preset_dir():
    """Keep custom Host AI presets beside the portable Studio installation."""
    import sys
    from pathlib import Path
    from .. import bootstrap
    root = Path(sys.executable).parent if getattr(sys, 'frozen', False) else bootstrap.studio_dir()
    return root / 'Presets' / 'HostAI'
