import sys
sys.path.insert(0, r'C:\Users\orimu\Desktop\edk2\BaseTools\Source\Python')
try:
    from Build.Build import main
    print('Import OK')
except Exception as e:
    print(f'Import error: {e}')
