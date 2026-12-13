# The app icon is the HXLoLi blog mascot's head on a pink tile, as PNGs made by tools/mascot-art.py
foreach size : ['16', '24', '32', '48', '64', '128', '256', '512']
  install_data(
    'hicolor' / '@0@x@0@'.format(size) / '@0@.png'.format(base_id),
    install_dir: iconsdir / 'hicolor' / '@0@x@0@'.format(size) / 'apps',
    rename: '@0@.png'.format(application_id)
  )
endforeach

install_data(
  '@0@-symbolic.svg'.format(base_id),
  install_dir: iconsdir / 'hicolor' / 'symbolic' / 'apps',
  rename: '@0@-symbolic.svg'.format(application_id)
)
