import unreal
out = r"C:/Users/Otaki445/AppData/Local/Temp/claude/s/747542998589/scratchpad"
lines = []
tex = unreal.load_asset('/Game/Artwork/Tex/Bitworld3')
lines.append('tex %s %s' % (tex.get_class().get_name(), [tex.blueprint_get_size_x(), tex.blueprint_get_size_y()] if hasattr(tex,'blueprint_get_size_x') else ''))
for p in ['compression_settings','srgb','filter','mip_gen_settings','lod_bias','max_texture_size','lod_group']:
    try: lines.append('%s %s' % (p, tex.get_editor_property(p)))
    except Exception as e: lines.append('%s ? %s' % (p, e))
mi = unreal.load_asset('/Game/Artwork/Tex/Bitworld3_Mat_Inst')
lines.append('mi parent %s' % mi.get_editor_property('parent').get_path_name())
for tp in mi.get_editor_property('texture_parameter_values'):
    lines.append('texparam %s %s' % (tp.parameter_info.name, tp.parameter_value.get_path_name() if tp.parameter_value else None))
for sp in mi.get_editor_property('scalar_parameter_values'):
    lines.append('scalar %s %s' % (sp.parameter_info.name, sp.parameter_value))
m = unreal.load_asset('/Game/Artwork/Tex/Bitworld3_Mat')
try:
    for e in unreal.MaterialEditingLibrary.get_used_textures(m): lines.append('used %s' % e.get_path_name())
except Exception as e: lines.append('used ? %s' % e)
task = unreal.AssetExportTask()
task.object = tex; task.filename = out + '/Bitworld3_src.png'; task.automated = True; task.prompt = False; task.replace_identical = True
task.exporter = unreal.TextureExporterPNG()
lines.append('export %s' % unreal.Exporter.run_asset_export_task(task))
open(out + '/ue_tex_probe.txt', 'w', encoding='utf-8').write('\n'.join(lines))
