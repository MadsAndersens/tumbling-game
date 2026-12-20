import base64, sys
tpl = open(sys.argv[1]).read(); js = open(sys.argv[2]).read(); glb = base64.b64encode(open(sys.argv[3], 'rb').read()).decode()
open(sys.argv[4], 'w').write(tpl.replace('__JS__', js.replace('</script', '<\\/script')).replace('__GLB__', glb))
