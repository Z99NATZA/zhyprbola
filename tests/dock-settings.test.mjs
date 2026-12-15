import assert from 'node:assert/strict';
import {spawnSync} from 'node:child_process';
import {existsSync, mkdirSync, mkdtempSync, readFileSync, readdirSync, readlinkSync,
    rmSync, symlinkSync, writeFileSync} from 'node:fs';
import {tmpdir} from 'node:os';
import {join} from 'node:path';
import {test} from 'node:test';
import {fileURLToPath} from 'node:url';

const script = fileURLToPath(new URL('../scripts/dock-settings', import.meta.url));
const profile = fileURLToPath(new URL('../defaults/dock-settings/', import.meta.url));

function fixture(t) {
    const dir = mkdtempSync(join(tmpdir(), 'zhyprbola settings '));
    t.after(() => rmSync(dir, {recursive: true, force: true}));
    const configHome = join(dir, 'config');
    const stateHome = join(dir, 'state');
    const config = join(configHome, 'zhyprbola');
    const backups = join(stateHome, 'zhyprbola', 'settings-backups');
    const run = (action, expectedStatus = 0) => {
        const result = spawnSync(script, [action], {
            encoding: 'utf8',
            env: {...process.env, XDG_CONFIG_HOME: configHome, XDG_STATE_HOME: stateHome},
        });
        assert.ifError(result.error);
        assert.equal(result.status, expectedStatus, result.stderr);
        return result;
    };
    return {dir, config, backups, run};
}

test('install seeds an empty configuration and preserves later edits', t => {
    const {config, run} = fixture(t);
    mkdirSync(config, {recursive: true});
    run('install');
    assert.deepEqual(readdirSync(config), readdirSync(profile));
    for (const name of readdirSync(profile)) {
        assert.deepEqual(readFileSync(join(config, name)), readFileSync(join(profile, name)));
    }
    writeFileSync(join(config, 'dock-position'), 'right');
    run('install');
    assert.equal(readFileSync(join(config, 'dock-position'), 'utf8'), 'right');
});

test('install leaves a legacy dock layout available to the migration code', t => {
    const {config, run} = fixture(t);
    mkdirSync(config, {recursive: true});
    writeFileSync(join(config, 'dock-groups'), 'running,zhyprbola');
    run('install');
    assert.deepEqual(readdirSync(config), ['dock-groups']);
});

test('override and restore preserve personal data and restore absent files and symlinks', t => {
    const {dir, config, backups, run} = fixture(t);
    mkdirSync(config, {recursive: true});
    const theme = join(dir, 'my-theme');
    writeFileSync(theme, 'custom theme');
    symlinkSync(theme, join(config, 'theme'));
    writeFileSync(join(config, 'tasks.json'), 'personal tasks');
    run('override');
    assert.deepEqual(readFileSync(join(config, 'theme')), readFileSync(join(profile, 'theme')));
    assert.equal(readFileSync(theme, 'utf8'), 'custom theme');
    assert.equal(readFileSync(join(config, 'tasks.json'), 'utf8'), 'personal tasks');
    assert.ok(existsSync(join(config, 'dock-layout')));

    run('override');
    assert.equal(readdirSync(backups).length, 1);
    run('restore');
    assert.equal(readlinkSync(join(config, 'theme')), theme);
    assert.equal(readFileSync(join(config, 'tasks.json'), 'utf8'), 'personal tasks');
    assert.ok(!existsSync(join(config, 'dock-layout')));
});

test('restore reports a missing backup without creating settings', t => {
    const {config, run} = fixture(t);
    assert.match(run('restore', 1).stderr, /No dock settings backup found/);
    assert.ok(!existsSync(config));
});
