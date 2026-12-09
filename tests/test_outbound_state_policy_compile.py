"""Compile the actual submission service, rather than only its pure grant table."""
from pathlib import Path
import os
import shutil
import subprocess
import pytest
ROOT=Path(__file__).resolve().parents[1]


def compiler_command():
    compiler=os.environ.get('WEATHER_CPP_COMPILER') or shutil.which('clang++') or shutil.which('g++')
    zig=Path.home()/'Documents/Codex/.v/weather-native-tools/ziglang/zig.exe'
    if not compiler and zig.exists():compiler=str(zig)
    if not compiler:pytest.skip('A host C++ compiler is required for full service type checking')
    command=[compiler]
    if Path(compiler).stem.lower()=='zig':
        lib=Path(compiler).parent/'lib'
        command += ['clang','-target','x86_64-windows-gnu','-ffreestanding','-nostdinc++']
        for directory in ('libcxx/include','libcxxabi/include','libc/include/any-windows-any','include'):
            command += ['-isystem',str(lib/directory)]
        command += ['-D_LIBCPP_HARDENING_MODE_DEFAULT=_LIBCPP_HARDENING_MODE_NONE',
                    '-D_LIBCPP_ASSERTION_SEMANTIC_DEFAULT=_LIBCPP_ASSERTION_SEMANTIC_IGNORE']
    return command+['-x','c++','-std=c++17','-fno-exceptions','-fno-rtti','-fsyntax-only']


@pytest.mark.parametrize('enabled',[False,True])
def test_actual_command_service_compiles_with_optional_grants(enabled):
    command=compiler_command()
    if enabled:command+=['-DUSE_COMMUNICATION_NET_STATE_POLICY_GRANTS']
    command+=[str(ROOT/'tests/outbound_state_policy_compile.cpp')]
    result=subprocess.run(command,capture_output=True,text=True,timeout=30)
    assert result.returncode==0,result.stdout+result.stderr


def test_compiler_regression_detects_policy_entry_wrapper_mistake():
    source=(ROOT/'components/communication_net_protocol/outbound_command_service.h').read_text(encoding='utf-8')
    original=source.replace('selected->policy.transport_count()', 'selected->transport_count()').replace('selected->policy.transport_at(0)', 'selected->transport_at(0)')
    assert original!=source
    command=compiler_command()+['-DUSE_COMMUNICATION_NET_STATE_POLICY_GRANTS','-I',str(ROOT/'components/communication_net_protocol'),'-']
    result=subprocess.run(command,input=original,capture_output=True,text=True,timeout=30)
    assert result.returncode!=0
    assert 'transport_count' in result.stderr and 'PolicyEntry' in result.stderr
