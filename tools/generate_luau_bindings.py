# Copyright (c) 2026, wingsummer
# SPDX-License-Identifier: BSD-3-Clause
# See 3rdparty/WingLuauQt/LICENSE for license information.

"""Generate host bindings using declarative interface and forwarding policies."""

from __future__ import annotations

import argparse
import json
import pathlib
import re
import sys
from string import Template

from hexdoc_codegen import generate_hexdoc
from luaulib_codegen import generate_builtins, public_module_names
from plugin_protocol import generate as generate_plugin_protocol
from qtluau_codegen.extensions import identifier, write
from qtluau_codegen.function_naming import function_style, snake_case
from qtluau_codegen.models import (
    JsonObject,
    object_field,
    object_list_field,
    string_list_field,
)
from qtluau_codegen.project import export_project
from qtluau_codegen.type_mapping import mapped_type


def text(parent: JsonObject, key: str, default: str = "") -> str:
    """Return a string configuration field, rejecting other JSON values."""
    value = parent.get(key, default)
    if not isinstance(value, str):
        raise ValueError(f"{key} must be a string")
    return value


def emit_private_helpers(policy: JsonObject) -> list[str]:
    """Generate private helper registration using the framework's Qt codecs.

    Typed helpers name a native function or a per-caller context method.
    Raw callbacks retain their C API stack contract and cannot be converted
    into ordinary single-result calls. Helpers do not enter public definitions.
    """
    lines: list[str] = []
    seen: set[tuple[str, str]] = set()
    for group in object_list_field(policy, "private_helpers"):
        namespace = identifier(text(group, "namespace"))
        lines.extend([
            "{", "using qtluau::QtArgument;", "using qtluau::qtToLua;",
            f'auto scope = luabridge::getGlobalNamespace(L).beginNamespace("{namespace}");',
        ])
        for function in object_list_field(group, "functions"):
            name = identifier(text(function, "name"))
            if (namespace, name) in seen:
                raise ValueError("Duplicate private helper: " + namespace + "." + name)
            seen.add((namespace, name))
            native = text(function, "native")
            method = text(function, "context_method")
            raw = function.get("raw", False)
            if not isinstance(raw, bool):
                raise ValueError("Private helper raw must be a boolean")
            if bool(native) == bool(method):
                raise ValueError("Private helper needs one native function or context method")
            if native and not re.fullmatch(r"[A-Za-z_]\w*(?:::[A-Za-z_]\w*)*", native):
                raise ValueError("Invalid private helper native symbol")
            if raw:
                if method or "parameters" in function or "result" in function:
                    raise ValueError("Raw private helpers must preserve their C API signature")
                lines.append(f'scope.addFunction("{name}", &{native});')
                continue
            parameters: list[str] = []
            arguments: list[str] = []
            for index, spelling in enumerate(string_list_field(function, "parameters")):
                converted = mapped_type(spelling)
                if converted is None:
                    raise ValueError("Unsupported private helper argument: " + spelling)
                parameters.append(f"{converted[0]} arg{index}")
                arguments.append(converted[2].format(expr=f"arg{index}"))
            result = text(function, "result")
            if not re.fullmatch(r"[A-Za-z_]\w*(?:::[A-Za-z_]\w*)*", result):
                raise ValueError("Invalid private helper result type")
            captures = "scriptContexts" if method else ""
            target = f"scriptContexts->forCaller(L)->{identifier(method)}" if method else native
            call = target + "(" + ", ".join(arguments) + ")"
            if method or result != "void":
                parameters.append("lua_State *L")
            body = (
                call + ";" if result == "void"
                else f"{result} result = {call}; return qtToLua(L, result);"
            )
            lines.append(
                f'scope.addFunction("{name}", [{captures}]({", ".join(parameters)}) {{ {body} }});'
            )
        lines.append("}")
    return lines


def emit_host_forwarders(manifest: JsonObject, policy: JsonObject, output: pathlib.Path) -> None:
    """Emit callback forwarding from scanned signatures and configured rules.

    Args:
        manifest: Generated native callback contracts.
        policy: Preamble, group bodies, method overrides and native assignments.
        output: Generated project root.

    Raises:
        ValueError: A required rule, group or output path is invalid.
    """
    lines = string_list_field(policy, "preamble")
    captures = ", ".join(string_list_field(policy, "captures"))
    binding_namespace = text(manifest, "namespace")
    rules = object_field(policy, "method_rules")
    groups = object_field(policy, "groups")
    fallbacks = object_field(policy, "fallbacks")
    for group in object_list_field(manifest, "native_bindings"):
        namespace = text(group, "namespace")
        module = text(group, "module")
        if module in {"qt", "dialogs", "clipboard", "toast"}:
            lines.append("if (!ApplicationMode::headless()) {")
            ui_group = True
        else:
            ui_group = False
        lines.append("{")
        lines.append(f"{text(group, 'callback_type')} {namespace}Callbacks;")
        group_policy = object_field(groups, namespace)
        seen: set[str] = set()
        for method in object_list_field(group, "methods"):
            callback = text(method, "callback")
            if callback in seen:
                continue
            seen.add(callback)
            types = string_list_field(method, "native_arguments")
            params = ", ".join(f"{typ} arg{i}" for i, typ in enumerate(types))
            caller = bool(group.get("pass_lua_state", False))
            if caller:
                params += (", " if params else "") + "lua_State *caller"
            native = text(method, "native_name")
            override = object_field(rules, native)
            args = string_list_field(override, "arguments", [f"arg{i}" for i in range(len(types))])
            arguments = ", ".join(args)
            result = text(method, "native_result")
            substitutions = {
                "native": text(override, "native", native),
                "arguments": arguments,
                "comma_arguments": ", " + arguments if args else "",
                "return_prefix": "return " if result != "void" else "",
                "fallback": text(fallbacks, native, result + "{}"),
            }
            body = Template(text(override, "body", text(group_policy, "body", text(policy, "default_body")))).substitute(substitutions)
            if caller and "scriptContexts" in captures:
                body = "auto *scriptContext = scriptContexts->forCaller(caller); " + body
            lines.append(f"{namespace}Callbacks.{callback} = [{captures}]({params}) -> {result} {{ {body} }};")
        module = text(group, "module")
        lines.append(f"{binding_namespace}::bind_{module or 'public'}_{namespace}(L, {namespace}Callbacks);")
        lines.append("}")
        if ui_group:
            lines.append("}")
    lines.extend(emit_private_helpers(policy))
    lines.extend(string_list_field(policy, "assignments"))
    destination = pathlib.Path(text(policy, "output"))
    if destination.is_absolute() or ".." in destination.parts:
        raise ValueError("forwarding output must remain inside the generated project")
    write(output / destination, "\n".join(lines) + "\n")
    dependencies = json.loads((output / "module_dependencies.json").read_text(encoding="utf-8"))
    modules = object_field(dependencies, "modules")
    headless = ["// Generated non-UI eager registrations.", "bindings::registerPublicModule(L);"]
    for name, entry in modules.items():
        if not isinstance(entry, dict):
            raise ValueError("Invalid generated module dependency entry")
        if name and not entry.get("require") and name not in {"qt", "dialogs", "clipboard", "toast"}:
            headless.append(f'bindings::registerModule(L, QStringLiteral("{name}"));')
    write(output / "generated/headless_initializers.inc", "\n".join(headless) + "\n")



def emit_forwarders(manifest: JsonObject, forwarding: JsonObject, output: pathlib.Path) -> None:
    ordinary = dict(manifest)

    emit_host_forwarders(ordinary, forwarding, output)
    plugin = dict(manifest)

    rules: JsonObject = {
        "preamble": [], "captures": ["this", "sender"],
        "default_body": 'if (!sender) { throw std::runtime_error("Plugin has expired"); } $return_prefix this->$native(sender.data()$comma_arguments);',
        "method_rules": {"invokeScriptService": {"body": "return ::invokeScriptService(*this, sender.data(), $arguments);"}},
        "assignments": [], "output": "generated/plugin_forwarders.inc"
    }
    for name in ("foreground", "background", "comment"):
        object_field(rules, "method_rules")[name] = object_field(object_field(forwarding, "method_rules"), name)
    emit_host_forwarders(plugin, rules, output)


def import_host_types(directory: pathlib.Path, manifest: JsonObject, modules: dict[str, str]) -> None:
    """Resolve non-global Qt and extension types for all host declarations."""
    preload = set(string_list_field(manifest, "definition_preload"))
    providers: dict[str, str] = {}
    prefix = text(manifest, "name")
    for component in directory.glob(f"{prefix}_types_*.d.luau"):
        if component.name in preload:
            continue
        source = component.read_text(encoding="utf-8")
        for symbol in re.findall(r"^ *(?:declare extern type|export type)\s+(\w+)", source, re.M):
            providers[symbol] = component.name
    for filename in modules.values():
        path = directory / filename
        source = path.read_text(encoding="utf-8")
        required = set(re.findall(r"\b_(?:qt|qtluau|ext)_\w+", source))
        imports: list[str] = []
        aliases: dict[str, str] = {}
        for symbol in sorted(required.intersection(providers)):
            provider = providers[symbol]
            if provider not in aliases:
                aliases[provider] = f"nativeTypes{len(aliases)}"
                imports.append(f'local {aliases[provider]} = require("./{provider}")')
            imports.append(f"type {symbol} = {aliases[provider]}.{symbol}")
        if imports:
            first, rest = source.split("\n", 1)
            write(path, "\n".join([first, *imports, rest]))


def emit_host_module_definitions(host: pathlib.Path, output: pathlib.Path, manifest: JsonObject) -> None:
    modules = generate_builtins(host, output / "definitions", text(manifest, "name"))
    if "plugin" in modules:
        raise ValueError("Duplicate host definition: plugin")
    modules["plugin"] = generate_plugin_protocol(host, output)
    import_host_types(output / "definitions", manifest, modules)
    names = set(object_field(manifest, "modules"))
    if collisions := names.intersection(modules):
        raise ValueError(f"Host definition conflicts with generated modules: {sorted(collisions)}")
    lines = [
        f'files.insert(QStringLiteral("{identifier(name)}"), directory.filePath(QStringLiteral("{filename}")));'
        for name, filename in sorted(modules.items())
    ]
    write(output / "generated/host_module_definitions.inc", "\n".join(lines) + "\n")
    api = json.loads((host / "luaulib/api.json").read_text(encoding="utf-8"))
    public_names = [f"    QStringLiteral({json.dumps(name)}),"
                    for name in public_module_names(api)]
    write(output / "generated/system_module_names.inc", "\n".join(public_names) + "\n")
    manifest["host_modules"] = modules
    write(output / "manifest.json", json.dumps(manifest, indent=2) + "\n")


def separate_symbol_catalog(output: pathlib.Path, manifest: JsonObject) -> None:
    """Keep symbol resources out of the installable Luau definitions."""
    catalog = output / "generated/symbol-catalog"
    catalog.mkdir(exist_ok=True)
    pages = {page.name: page for page in (output / "definitions").glob("*_symbols*.json")}
    # The staging tree can still contain catalog pages from the previous export.
    for previous in catalog.glob("*_symbols*.json"):
        if previous.name not in pages:
            previous.unlink()
    for name, page in pages.items():
        page.replace(catalog / name)
    manifest["symbol_catalog"] = (catalog / text(manifest, "symbol_catalog")).relative_to(output).as_posix()


def name_native_properties(config: JsonObject, output: pathlib.Path) -> None:
    """Match SDK property keys to the snake_case names in Luau declarations.

    WingLuauQt applies its naming pass to methods but registers properties
    verbatim. Opt in per value type to preserve existing public SDK keys.
    """
    if function_style(config) != "snake_case":
        return
    property_key = re.compile(r'(\.addProperty\(")(\w+)(")')
    for index, api in enumerate(object_list_field(config, "native_apis")):
        types = object_field(api, "types")
        for native in types:
            rule = object_field(types, native)
            if not rule.get("snake_case_properties"):
                continue
            namespace = identifier(text(rule, "namespace"))
            name = identifier(text(rule, "name"))
            path = output / "generated" / f"native_{index}_{namespace}_{name}.cpp"
            source = path.read_text(encoding="utf-8")
            rewritten = property_key.sub(
                lambda m: m[1] + snake_case(m[2]) + m[3], source
            )
            if rewritten != source:
                path.write_text(rewritten, encoding="utf-8")


def main() -> int:
    """Generate from codegen configuration; command-line paths override defaults."""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--project", type=pathlib.Path, default=pathlib.Path(__file__).resolve().parent.parent / "codegen/generation.json")
    parser.add_argument("--host", type=pathlib.Path)
    parser.add_argument("--config", type=pathlib.Path)
    parser.add_argument("--out", type=pathlib.Path)
    parser.add_argument("--build-dir", type=pathlib.Path, help="Build directory for configuration-relative output (required without --out)")
    args = parser.parse_args()
    project_path = args.project.resolve()
    project: JsonObject = json.loads(project_path.read_text(encoding="utf-8"))
    host = (args.host or project_path.parent.parent).resolve()
    config_path = args.config or project_path.parent / text(project, "bindings")
    if args.out is None and args.build_dir is None:
        parser.error("pass --build-dir or --out to select build output")
    output = args.out if args.out is not None else args.build_dir.resolve() / text(project, "output")
    output = output.resolve()
    configuration_root = host / "codegen"
    if output == host or output == configuration_root or configuration_root in output.parents:
        parser.error("generated output must not overwrite the host or codegen configuration directory")
    config: JsonObject = json.loads(config_path.read_text(encoding="utf-8"))
    if sys.platform == "win32":
        # Qt's MSVC build does not export the private shared-data destructor
        # instantiated by the inline QFontVariableAxis value constructor.
        excluded = object_field(config, "exclude")
        excluded["classes"] = [
            *string_list_field(excluded, "classes"), "QFontVariableAxis"
        ]
        config["exclude"] = excluded
    forwarding: JsonObject = json.loads((project_path.parent / text(project, "forwarding")).read_text(encoding="utf-8"))
    def postprocess(manifest: JsonObject, staging: pathlib.Path) -> None:
        name_native_properties(config, staging)
        emit_forwarders(manifest, forwarding, staging)
        generate_hexdoc(manifest, config, staging)
        separate_symbol_catalog(staging, manifest)
        emit_host_module_definitions(host, staging, manifest)

    manifest = export_project(config, output, host, postprocess=postprocess)
    print(f"Generated {manifest['name']} in {output}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
