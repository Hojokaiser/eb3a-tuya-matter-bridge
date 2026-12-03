// Entry of the ESP32-hosted page: the Tuya panel's home page, rendered in a normal browser.
import React from 'react';
import ReactDOM from 'react-dom';
import { Home } from '../src/pages/home/index';

ReactDOM.render(<Home />, document.getElementById('root'));
