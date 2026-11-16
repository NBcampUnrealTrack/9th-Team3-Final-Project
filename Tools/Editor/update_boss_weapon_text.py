"""Narrow text-only update. Run through Unreal's PythonScript commandlet.

Requires -BossWeaponTextOut=<audit-folder> and -BossWeaponTextMode=Inspect|Apply|Verify.
Exports all authored fields so non-text changes fail the audit. Never renames an asset.
"""
import json
import re
from pathlib import Path
import unreal

command_line = unreal.SystemLibrary.get_command_line()
def argument(name):
    import re
    match = re.search(r'-' + name + r'=(?:"([^"]+)"|(\S+))', command_line)
    assert match, name
    return match.group(1) or match.group(2)

out = Path(argument('BossWeaponTextOut'))
mode = argument('BossWeaponTextMode')
assert mode in ('Inspect', 'Apply', 'Verify')
out.mkdir(parents=True, exist_ok=True)
targets = [
    ('Janyeol', '염혼', '불이 남긴 흔적. 잔열의 몸과 불탄 문명의 흔적이 거친 칼날.'),
    ('Janhyang', '공명', '괴수가 사라진 뒤에도 남아 있는 울림.'),
    ('Heukgwan', '몰락', '하늘을 덮던 검은 왕관이 꺾인 흔적.'),
]

def read_export(filename):
    data = filename.read_bytes()
    return data.decode('utf-16' if data.startswith((b'\xff\xfe', b'\xfe\xff')) else 'utf-8-sig')

def export(obj, filename):
    task = unreal.AssetExportTask()
    task.object = obj
    task.filename = str(filename)
    task.automated = True
    task.prompt = False
    task.replace_identical = True
    task.exporter = unreal.ObjectExporterT3D()
    assert unreal.Exporter.run_asset_export_task(task), obj.get_path_name()
    return read_export(filename)

def without_text(value):
    return '\n'.join(line for line in value.splitlines()
                     if not line.strip().startswith(('DisplayName=', 'Description=')))

def authored_text(baseline, field, source):
    # Preserve the existing localization identity as well as the weapon's item ID.
    match = re.search(r'^\s*' + field + r'=NSLOCTEXT\("([^"]*)", "([^"]+)"', read_export(baseline), re.MULTILINE)
    assert match, field + ': expected an authored localized text property'
    data = unreal.PolyglotTextData(category=unreal.LocalizedTextSourceCategory.GAME,
                                  native_culture='ko', namespace=match.group(1),
                                  key=match.group(2), native_string=source)
    text = unreal.TextLibrary.polyglot_data_to_text(data)
    assert str(text) == source
    return text

report = []
loaded = []
for boss, name, description in targets:
    path = f'/Game/Knight/Data/Equipment/{boss}/DA_Equipment_{boss}_Weapon'
    weapon = unreal.load_asset(path)
    recipe = unreal.load_asset(f'/Game/Knight/Data/Equipment/{boss}/Recipes/DA_Recipe_Equipment_{boss}_Weapon')
    assert weapon and recipe and recipe.get_editor_property('result') == weapon, path
    assert weapon.get_class().get_name() == 'knightWeaponItemDefinition', path
    loaded.append((boss, name, description, weapon, recipe))

for boss, name, description, weapon, recipe in loaded:
    baseline = out / (boss + '.before.txt')
    recipe_baseline = out / (boss + '.recipe.before.txt')
    if mode == 'Inspect':
        for obj, destination in ((weapon, baseline), (recipe, recipe_baseline)):
            if destination.exists():
                assert export(obj, out / (destination.stem + '.resume.txt')) == read_export(destination)
            else:
                export(obj, destination)
    else:
        assert baseline.exists() and recipe_baseline.exists()
        if mode == 'Apply':
            current = export(weapon, out / (boss + '.pre_apply.txt'))
            assert without_text(current) == without_text(read_export(baseline))
            weapon.set_editor_property('display_name', authored_text(baseline, 'DisplayName', name))
            weapon.set_editor_property('description', authored_text(baseline, 'Description', description))
            assert unreal.EditorAssetLibrary.save_loaded_asset(weapon, only_if_is_dirty=True)
        assert str(weapon.get_editor_property('display_name')) == name
        assert str(weapon.get_editor_property('description')) == description
        actual = export(weapon, out / (boss + '.' + mode.lower() + '.txt'))
        assert without_text(actual) == without_text(read_export(baseline)), boss + ': non-text field changed'
        for field in ('DisplayName', 'Description'):
            identity = re.search(r'^\s*' + field + r'=NSLOCTEXT\("[^"]*", "[^"]+", ', read_export(baseline), re.MULTILINE)
            assert identity and identity.group(0) in actual, boss + ': text identity changed'
        actual_recipe = export(recipe, out / (boss + '.recipe.' + mode.lower() + '.txt'))
        assert actual_recipe == read_export(recipe_baseline), boss + ': recipe changed'
    row = dict(asset=weapon.get_path_name(), primary_asset_id='Item:' + weapon.get_name(),
               display_name=str(weapon.get_editor_property('display_name')),
               description=str(weapon.get_editor_property('description')),
               recipe=recipe.get_path_name())
    report.append(row)
    unreal.log('BOSS_WEAPON_TEXT ' + json.dumps(row, ensure_ascii=False))

(out / (mode.lower() + '.json')).write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding='utf-8')
unreal.log('BOSS_WEAPON_TEXT_COMPLETE mode=' + mode)
